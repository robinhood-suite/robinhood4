# This file is part of RobinHood
# Copyright (C) 2026 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

import os

import yaml
import ctypes
import ctypes.util
from ctypes import (
    c_int,
    c_uint,
    c_bool,
    c_char_p,
    c_void_p,
    Structure,
    POINTER,
    Union,
)
from ctypes import CFUNCTYPE

from rbhpolicy.config.utils import action_verb, validate_action_parameters

STOP_CB_TYPE = CFUNCTYPE(c_int)

# Keep references to callback wrappers alive to avoid GC while C may call them
_stop_cb_refs = {}

backend_override = None
database_override = None

# Source and mirror URIs, set by config() when the configuration file is
# loaded; None until then.
backend = None
database = None

# errno-aware: bindings that report failures through errno
# (e.g. rbh_backend_fsentry_from_path) are read with ctypes.get_errno()
librbh = ctypes.CDLL("librobinhood.so", use_errno=True)

libc = ctypes.CDLL(ctypes.util.find_library('c'))
libc.free.argtypes = [c_void_p]
libc.free.restype = None

# struct rbh_filter* (opaque to avoid mapping)
rbh_mut_iterator_p = c_void_p
rbh_backend_p = c_void_p
rbh_filter_p = c_void_p

librbh.rbh_filter_and.restype = rbh_filter_p
librbh.rbh_filter_and.argtypes = [rbh_filter_p, rbh_filter_p]

librbh.rbh_filter_or.restype = rbh_filter_p
librbh.rbh_filter_or.argtypes = [rbh_filter_p, rbh_filter_p]

librbh.rbh_filter_not.restype = rbh_filter_p
librbh.rbh_filter_not.argtypes = [rbh_filter_p]

librbh.rbh_filter_validate.restype = ctypes.c_int
librbh.rbh_filter_validate.argtypes = [rbh_filter_p]

librbh.build_filter_from_uri.restype = rbh_filter_p
librbh.build_filter_from_uri.argtypes = [c_char_p, ctypes.POINTER(c_char_p)]

librbh.rbh_backend_from_uri.restype = rbh_backend_p
librbh.rbh_backend_from_uri.argtypes = [c_char_p, c_bool]

librbh.rbh_backend_get_source_backend.restype = c_char_p
librbh.rbh_backend_get_source_backend.argtypes = [c_void_p]

librbh.rbh_backend_get_mountpoint.restype = c_char_p
librbh.rbh_backend_get_mountpoint.argtypes = [c_void_p]

librbh.rbh_pe_free_backend.restype = None
librbh.rbh_pe_free_backend.argtypes = [c_void_p]

librbh.rbh_collect_fsentries.restype = rbh_mut_iterator_p
librbh.rbh_collect_fsentries.argtypes = [rbh_backend_p, rbh_filter_p]

librbh.rbh_pe_execute.restype = c_int
librbh.rbh_pe_execute.argtypes = [rbh_mut_iterator_p, rbh_backend_p, c_char_p,
                                  c_void_p]

librbh.rbh_trigger_query_stat.restype = c_int
librbh.rbh_trigger_query_stat.argtypes = [rbh_backend_p, rbh_filter_p,
                                          ctypes.c_uint32,
                                          ctypes.POINTER(ctypes.c_int64)]

class RbhPolicySort(Structure):
    _fields_ = [
        ("by", c_char_p),
        ("ascending", c_bool),
    ]

librbh.rbh_collect_fsentries.restype = rbh_mut_iterator_p
librbh.rbh_collect_fsentries.argtypes = [rbh_backend_p, rbh_filter_p,
                                         POINTER(RbhPolicySort)]

# Keep the _fields_ of the two parameter structs below in sync with
# builtin_action_parameters in utils.py and with struct
# rbh_delete_params/rbh_log_params in robinhood/action.h, in the same
# order: the ctypes layout must match the C struct. test_cpython.py
# guards the Python-side synchronization, field order included.
class RbhDeleteParams(Structure):
    _fields_ = [
        ("remove_empty_parent", c_bool),
        ("remove_parents_below", c_char_p),
        ("count", ctypes.c_size_t),
    ]

class RbhLogParams(Structure):
    _fields_ = [
        ("format", c_char_p),
        ("count", ctypes.c_size_t),
        ("output", c_char_p),
    ]

class RbhParamsUnion(Union):
    _fields_ = [
        ("generic", c_char_p),
        ("delete", RbhDeleteParams),
        ("log", RbhLogParams),
    ]

class RbhRule(Structure):
    _fields_ = [
        ("name", c_char_p),
        ("filter", rbh_filter_p),
        ("action", c_char_p),
        ("parameters", RbhParamsUnion),
    ]

class RbhPolicy(Structure):
    _fields_ = [
        ("name", c_char_p),
        ("filter", rbh_filter_p),
        ("action", c_char_p),
        ("parameters", RbhParamsUnion),
        ("rules", POINTER(RbhRule)),
        ("rule_count", ctypes.c_size_t),
        ("sort", RbhPolicySort),
        ("stop_cb", STOP_CB_TYPE),
    ]

def parse_count(raw):
    if raw is None:
        return 0
    if not isinstance(raw, int):
        raise TypeError("count parameter must be an integer")
    if raw < 0:
        raise ValueError("count parameter must be >= 0")
    return raw

def make_c_parameters(action: str, params: dict):
    action = action or ""
    validate_action_parameters(action, params)
    # Extract the built-in verb, mirroring rbh_pe_parse_action: cmd:/py:
    # actions are generic, only delete/log have typed parameters
    verb = action_verb(action)

    if verb == "delete":
        p = RbhDeleteParams()
        p.remove_empty_parent = bool(params.get("remove_empty_parent", False))
        p.count = parse_count(params.get("count"))

        below = params.get("remove_parents_below")
        if below is not None and not isinstance(below, str):
            raise ValueError("remove_parents_below parameter must be a "
                             f"string, got {type(below).__name__}")
        if below and not below.startswith('/'):
            raise ValueError("remove_parents_below parameter must be absolute")
        p.remove_parents_below = below.encode() if below else None

        return ("delete", p)

    elif verb == "log":
        p = RbhLogParams()
        p.count = parse_count(params.get("count"))
        log_format = params.get("format")
        if log_format is not None and not isinstance(log_format, str):
            raise ValueError(f"format parameter must be a string, got "
                             f"{type(log_format).__name__}")
        p.format = log_format.encode() if log_format else None
        log_output = params.get("output")
        if log_output is not None and not isinstance(log_output, str):
            raise ValueError(f"output parameter must be a string, got "
                             f"{type(log_output).__name__}")
        p.output = log_output.encode() if log_output else None
        return ("log", p)

    try:
        yaml_bytes = yaml.safe_dump(params or {}).encode()
    except yaml.YAMLError as e:
        # defense in depth: validation rejects unserializable values,
        # but a raw yaml error (e.g. a subclass instance that passed an
        # isinstance check) would escape the (TypeError, ValueError)
        # context wrapping of the callers
        raise ValueError(f"cannot serialize action parameters: {e}") from None
    return ("generic", yaml_bytes)

def make_c_rules(py_rules):
    arr = (RbhRule * len(py_rules))()
    for i, rule in enumerate(py_rules):
        try:
            kind, value = make_c_parameters(rule.action, rule.parameters)
        except (TypeError, ValueError) as e:
            raise ValueError(f"rule '{rule.name}': {e}") from None
        rule_filter = rule.to_filter()
        if rule_filter is None:
            raise ValueError(f"rule '{rule.name}': failed to build a "
                             f"filter from its condition "
                             f"{rule.condition!r}")
        arr[i].name = rule.name.encode()
        arr[i].filter = rule_filter
        arr[i].action = (rule.action or "").encode()

        if kind == "delete":
            arr[i].parameters.delete = value
        elif kind == "log":
            arr[i].parameters.log = value
        else:
            arr[i].parameters.generic = value
    return arr, len(py_rules)

def make_c_policy(py_policy):
    rules_arr, rules_len = make_c_rules(py_policy.rules)
    try:
        kind, value = make_c_parameters(py_policy.action,
                                        py_policy.parameters)
    except (TypeError, ValueError) as e:
        raise ValueError(f"policy '{py_policy.name}': {e}") from None
    c_policy = RbhPolicy()
    c_policy.name = py_policy.name.encode()
    policy_filter = py_policy.to_filter()
    if policy_filter is None:
        raise ValueError(f"policy '{py_policy.name}': failed to build a "
                         f"filter from its target {py_policy.target!r}")
    c_policy.filter = policy_filter
    c_policy.action = (py_policy.action or "").encode()

    if kind == "delete":
        c_policy.parameters.delete = value
    elif kind == "log":
        c_policy.parameters.log = value
    else:
        c_policy.parameters.generic = value

    c_policy.rules = rules_arr
    c_policy.rule_count = rules_len

    if getattr(py_policy, "sort", None):
        sort_by = py_policy.sort["sort_by"].encode()
        c_policy.sort.by = sort_by
        c_policy._sort_by_keep_alive = sort_by
        c_policy.sort.ascending = (py_policy.sort["sort_order"] == "asc")
    else:
        c_policy.sort.by = None
        c_policy.sort.ascending = True

    from rbhpolicy.config.triggers.triggers import (
            evaluate_trigger,
            TriggerContext,
    )

    if getattr(py_policy, "stopthreshold", None):
        def stop_trigger_cb():
            try:
                decision = evaluate_trigger(
                    py_policy.threshold,
                    TriggerContext(manual_mode=False,
                                   database_uri=get_database()),
                )
                return 1 if decision.matched else 0
            except Exception:
                return 0

        cb_func = STOP_CB_TYPE(stop_trigger_cb)
        c_policy.stop_cb = cb_func
        _stop_cb_refs[py_policy.name] = cb_func
    else:
        c_policy.stop_cb = STOP_CB_TYPE()

    return c_policy

def build_filter(args):
    global backend # The URI, comes from the configuration file.
    if backend is None:
        raise RuntimeError("The 'backend' variable (the URI) is not "
                           "initialized.")

    if not isinstance(args, list) or len(args) != 2:
        raise ValueError("The function expects a list of two strings: "
                         "[predicate, value]")

    c_args = [arg.encode() for arg in args] + [None]
    argv = (c_char_p * len(c_args))(*c_args)

    return librbh.build_filter_from_uri(backend.encode(), argv)

def collect_fs_entries(rbhfilter, policy_obj=None):
    backend = open_database_backend()

    sort = None
    sort_by = None

    if policy_obj is not None and getattr(policy_obj, "sort", None):
        sort_by = policy_obj.sort["sort_by"].encode()
        sort_value = RbhPolicySort()
        sort_value.by = sort_by
        sort_value.ascending = (policy_obj.sort["sort_order"] == "asc")
        sort = ctypes.byref(sort_value)

    it = librbh.rbh_collect_fsentries(backend, rbhfilter, sort)

    return it, backend

def rbh_pe_execute(mirror_iter, mirror_backend, policy_obj):
    global backend
    c_policy = make_c_policy(policy_obj)
    fs_uri_c = backend.encode('utf-8')

    result = librbh.rbh_pe_execute(mirror_iter, mirror_backend, fs_uri_c,
                                   ctypes.byref(c_policy))

    return result

def trigger_query_stat(rbh_filter, stat_field):
    """
    Query aggregated statistics from the database backend.

    @param rbh_filter   pre-built filter from build_filter(); NULL queries all
    @param stat_field   0 for count, RBH_STATX_SIZE, etc.

    @return             aggregated value (count or sum)
    """
    backend = open_database_backend()

    result = ctypes.c_int64()
    rc = librbh.rbh_trigger_query_stat(backend, rbh_filter,
                                       ctypes.c_uint32(stat_field),
                                       ctypes.byref(result))

    if rc != 0:
        raise RuntimeError(f"rbh_trigger_query_stat failed: {rc}")

    return result.value

def rbh_filter_and(filter1, filter2):
    return librbh.rbh_filter_and(filter1, filter2)

def rbh_filter_or(filter1, filter2):
    return librbh.rbh_filter_or(filter1, filter2)

def rbh_filter_not(filter1):
    return librbh.rbh_filter_not(filter1)

def rbh_filter_validate(filter1):
    return librbh.rbh_filter_validate(filter1)

def rbh_filter_free(ptr):
    if ptr:
        libc.free(ptr)

class RbhValueMap(Structure):
    """struct rbh_value_map (pairs come first, then the count)."""
    _fields_ = [
        ("pairs", c_void_p),
        ("count", ctypes.c_size_t),
    ]

class RbhFilterProjection(Structure):
    """struct rbh_filter_projection: fields a backend should fill."""
    class _Xattrs(Structure):
        _fields_ = [
            ("ns", RbhValueMap),
            ("inode", RbhValueMap),
        ]

    _fields_ = [
        ("fsentry_mask", c_uint),
        ("statx_mask", c_uint),
        ("xattrs", _Xattrs),
    ]

# Values of RBH_FP_ALL (robinhood/fsentry.h) and RBH_STATX_ALL
# (robinhood/statx.h)
RBH_FP_ALL = 0x007f
RBH_STATX_ALL = 0x7fe01fff

librbh.rbh_filter_matches_fsentry.restype = c_bool
librbh.rbh_filter_matches_fsentry.argtypes = [rbh_filter_p, c_void_p]

librbh.rbh_backend_fsentry_from_path.restype = c_void_p
librbh.rbh_backend_fsentry_from_path.argtypes = [
    rbh_backend_p,
    c_char_p,
    POINTER(RbhFilterProjection),
]

class FsentryLookupError(RuntimeError):
    """A backend could not return the fsentry of a path."""

    def __init__(self, errno):
        self.errno = errno
        super().__init__("cannot fetch entry from the database: "
                         f"{os.strerror(errno)} ({errno})")

def open_database_backend():
    """Open a read-only backend on the database set by config()."""
    global database
    if not database:
        raise RuntimeError("No database configured: the configuration file "
                           "must call config(database=...)")

    uri_c = c_char_p(database.encode("utf-8"))
    backend = librbh.rbh_backend_from_uri(uri_c, True)
    if not backend:
        raise RuntimeError("Failed to create database backend")

    return backend

def backend_mountpoint(backend):
    """Return the mountpoint recorded in the backend, if any."""
    raw = librbh.rbh_backend_get_mountpoint(backend)
    return raw.decode("utf-8") if raw else None

def fsentry_from_path(backend, path):
    """
    Fetch the fsentry of an entry from a backend, using its path.

    The path is relative to the root of the filesystem the backend manages
    (leading '/' included), as recorded in the database.

    @return  an opaque pointer to a C-allocated fsentry, to be released with
             free_fsentry()
    """
    projection = RbhFilterProjection()
    projection.fsentry_mask = RBH_FP_ALL
    projection.statx_mask = RBH_STATX_ALL
    # Zeroed xattrs maps: a count of 0 means "every xattr"

    ctypes.set_errno(0)
    fsentry = librbh.rbh_backend_fsentry_from_path(
        backend, path.encode("utf-8"), ctypes.byref(projection))
    if not fsentry:
        raise FsentryLookupError(ctypes.get_errno())

    return fsentry

def filter_matches_fsentry(rbhfilter, fsentry):
    """Evaluate a pre-built filter against an fsentry, locally."""
    return bool(librbh.rbh_filter_matches_fsentry(rbhfilter, fsentry))

def free_fsentry(fsentry):
    if fsentry:
        libc.free(fsentry)

def free_backend(backend):
    if backend:
        librbh.rbh_pe_free_backend(backend)

def set_backend(uri: str):
    global backend
    backend = uri

def resolve_backend_info(uri: str, getter) -> str:
    if not uri:
        return None

    uri_c = c_char_p(uri.encode("utf-8"))
    backend_ptr = librbh.rbh_backend_from_uri(uri_c, True)
    if not backend_ptr:
        return None

    try:
        raw = getter(backend_ptr)
        if not raw:
            return None

        return raw.decode()
    finally:
        librbh.rbh_pe_free_backend(backend_ptr)


def resolve_backend_type(uri: str) -> str:
    return resolve_backend_info(uri, librbh.rbh_backend_get_source_backend)

def resolve_backend_mountpoint(uri: str) -> str:
    return resolve_backend_info(uri, librbh.rbh_backend_get_mountpoint)

def set_database(uri: str):
    global database
    database = uri

def get_database():
    global database
    return database

def set_evaluation_interval(interval):
    global evaluation_interval
    evaluation_interval = interval

def set_config_override(backend=None, database=None):
    global backend_override
    global database_override

    backend_override = backend
    database_override = database

# Initialize global policy engine settings used by admin config scripts.
# Sets `backend`, `database` and `evaluation_interval` variables.
# The `filesystem` field represents the URI of the actual underlying storage
# system. This value already exists in the database, but we ask the user to
# define it here to make the configuration more readable. Having both URIs
# visible in the policy engine config makes the target system explicit and
# also allows overriding the stored value in the future without modifying
# the database.
def config(*, filesystem, database, evaluation_interval):
    """Initialize backend, database and evaluation interval."""
    from rbhpolicy.config.config_validator import validate_config

    if backend_override is not None:
        filesystem = backend_override

    if database_override is not None:
        database = database_override

    validate_config(filesystem, database, evaluation_interval)
    set_backend(filesystem)
    set_database(database)
    set_evaluation_interval(evaluation_interval)
