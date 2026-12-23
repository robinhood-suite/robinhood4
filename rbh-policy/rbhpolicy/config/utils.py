# This file is part of RobinHood
# Copyright (C) 2025 Commissariat a l'energie atomique et aux energies
#            alternatives
#
# SPDX-License-Identifier: LGPL-3.0-or-later

import re
from datetime import datetime

policy_sort_orders = {"asc", "desc"}

def normalize_policy_sort(sort):
    """Normalize policy sort settings.

    Accepted shapes:
      - None
      - {"sort_by": "atime", "sort_order": "asc"}

    Returns:
      - None if no sort requested
      - dict with backend field name and order:
                {"sort_by": "atime", "sort_order": "desc"}
    """
    if sort is None:
        return None

    if not isinstance(sort, dict):
        raise TypeError("sort must be a dict with keys 'sort_by' and "
                        "optional 'sort_order'")

    allowed = {"sort_by", "sort_order"}
    extra_keys = set(sort.keys()) - allowed
    if extra_keys:
        raise ValueError("sort contains unsupported key(s): "
                         f"{', '.join(sorted(extra_keys))}")

    if "sort_by" not in sort:
        raise ValueError("sort.sort_by is required")

    raw_sort_by = sort.get("sort_by")
    if not isinstance(raw_sort_by, str) or not raw_sort_by.strip():
        raise ValueError("sort.sort_by must be a non-empty string")

    sort_by = raw_sort_by

    sort_order = sort.get("sort_order", "desc")
    if not isinstance(sort_order, str):
        raise TypeError("sort.sort_order must be a string")

    if sort_order not in policy_sort_orders:
        raise ValueError("sort.sort_order must be one of: asc, desc "
                         "(lowercase)")

    return {
        "sort_by": sort_by,
        "sort_order": sort_order,
    }

def parse_storage_unit(value: str):
    """Parse storage size like '10MB' to find-compatible format."""
    units = {
        "B":  "c",
        "c":  "c",
        "KB": "k",
        "k":  "k",
        "MB": "M",
        "M":  "M",
        "GB": "G",
        "G":  "G",
        "TB": "T",
        "T":  "T",
        "PB": "P",
        "P":  "P",
        "EB": "E",
        "E":  "E",
    }

    match = re.match(r"^(\d+)([a-zA-Z]+)$", value)
    if not match:
        raise ValueError(f"Invalid storage format: '{value}'")

    number, unit = match.groups()
    if unit not in units:
        raise ValueError(f"Unsupported unit: '{unit}'")

    return f"{number}{units[unit]}"

def parse_file_type(value: str):
    """Convert file type string like 'file' to find-compatible flag."""
    types = {
        "file": "f",
        "f": "f",
        "dir": "d",
        "d": "d",
        "symlink": "l",
        "l": "l",
        "block": "b",
        "b": "b",
        "char": "c",
        "c": "c",
        "fifo": "p",
        "p": "p",
        "socket": "s",
        "s": "s"
    }

    key = value.lower()
    if key not in types:
        raise ValueError(f"Unknown file type: '{value}'")

    return types[key]

def parse_time_unit(value: str):
    """Parse time like '2h' or '1w' to days or minutes."""
    units = {
        "m": 1,
        "minute": 1, "minutes": 1,
        "h": 60,
        "hour": 60, "hours": 60,
        "d": 1440,
        "day": 1440, "days": 1440,
        "w": 10080,
        "week": 10080, "weeks": 10080,
        "mo": 43200,
        "month": 43200, "months": 43200,
        "y": 525600,
        "year": 525600, "years": 525600
    }

    match = re.match(
        r"^(\d+)\s?(months?|minutes?|weeks?|years?|hours?|days?|mo|[mhdwy])$",
        value,
        re.IGNORECASE
    )

    if not match:
        raise ValueError(f"Invalid time format: '{value}'")

    amount, unit = match.groups()
    unit = unit.lower()
    total_minutes = int(amount) * units[unit]

    if total_minutes < 1440:
        return str(total_minutes), "m"
    else:
        return str(total_minutes // 1440), "d"

def parse_quantity_unit(value: str):
    """Parse quantity like '100k' or '2Bn' into integer string."""
    units = {
        "k": 1_000,
        "M": 1_000_000,
        "B": 1_000_000_000,
        "T": 1_000_000_000_000
    }

    match = re.match(r"^(\d+)(k|M|B|T)$", value)
    if not match:
        raise ValueError(f"Invalid quantity format: '{value}'")

    number, unit = match.groups()
    return str(int(number) * units[unit])

def parse_int(value: str):
    """Accept plain integers without any unit."""
    if re.fullmatch(r"\d+", value):
        return value
    raise ValueError(f"Not a plain integer: '{value}'")


def parse_date(value: str):
    """Parse human-readable date into datetime string."""
    known_formats = [
        "%Y-%m-%d",            # 2024-07-30 ISO
        "%Y-%m-%dT%H:%M:%S",   # 2024-07-30T13:45:00 ISO

        "%d/%m/%Y",            # 30/07/2024
        "%d-%m-%Y",            # 30-07-2024
        "%Y/%m/%d",            # 2024/07/30

        "%Y.%m.%d",            # 2024.07.30
        "%d.%m.%Y",            # 30.07.2024
    ]

    for fmt in known_formats:
        try:
            dt = datetime.strptime(value, fmt)
            return dt.isoformat()
        except ValueError:
            continue

    raise ValueError(f"Invalid date format: '{value}'")

def parse_unit(value: str, filter_key: str = None):
    """
    Parse a string representing a value with optional unit.

    Tries to detect and convert the value as one of:
    - storage size (e.g. "10MB" → "10M")
    - quantity (e.g. "100k" → "100000")
    - time (e.g. "2h" → "120", with suffix "m" or "d")
    - file type (e.g. "dir" → "d")
    - plain integer (e.g. "42" → "42")
    - date (e.g. "2025-07-30" → "2025-07-30T00:00:00")

    Args:
        value: The string to parse
        filter_key: The filter context (e.g. "Size", "UID", "DirCount")
                   Used to prioritize storage vs quantity parsing

    Returns:
        tuple[str, str, str | None]: (value, kind, unit)
        - value: the normalized string (e.g. "100000", "10M", "d")
        - kind: one of "storage", "quantity", "time", "file_type", "int"
        - unit:
            - "m" if time is returned in minutes
            - "d" if time is returned in days
            - None for all other kinds
    """
    # Prioritize storage for Size filter, quantity for others
    if filter_key == "Size":
        parsers = [
            ("storage", parse_storage_unit),
            ("quantity", parse_quantity_unit),
            ("time", parse_time_unit),
            ("file_type", parse_file_type),
            ("int", parse_int),
            ("date", parse_date)
        ]
    else:
        parsers = [
            ("quantity", parse_quantity_unit),
            ("storage", parse_storage_unit),
            ("time", parse_time_unit),
            ("file_type", parse_file_type),
            ("int", parse_int),
            ("date", parse_date)
        ]

    for kind, parser in parsers:
        try:
            result = parser(value)
            if kind == "time":
                val, suffix = result
                return val, kind, suffix
            else:
                return result, kind, None
        except ValueError:
            continue

    raise ValueError(f"No unit recognized in '{value}'")

def split_number_suffix(val: str):
    m = re.match(r"^(\d+)([A-Za-z]*)$", val)
    if not m:
        raise ValueError(f"Invalid numeric+suffix format: '{val}'")
    num = int(m.group(1))
    suffix = m.group(2) or ""
    return num, suffix

def translate_operator(num: int, operator: str):
    """Convert a comparison operator into the corresponding find-style prefix."""
    if operator == "eq":
        return str(num)
    elif operator == "gt":
        return f"+{num}"
    elif operator == "ge":
        return f"+{max(num - 1, 0)}"
    elif operator == "lt":
        return f"-{num}"
    elif operator == "le":
        return f"-{num + 1}"
    else:
        raise ValueError(f"Unsupported operator: {operator}")

def handle_size(parsed_val: str, kind: str, operator: str):
    if kind == "int":
        parsed_val = f"{parsed_val}c"
        kind = "storage"
    num, suffix = split_number_suffix(parsed_val)
    return translate_operator(num, operator) + suffix

def handle_dircount(parsed_val: str, operator: str):
    num = int(parsed_val)
    return translate_operator(num, operator)

def handle_time(parsed_val: str, operator: str):
    num = int(parsed_val)
    return translate_operator(num, operator)

def translate_condition(key: str, operator: str, value: str):
    keys_strings = {"Path", "Name", "IName", "User", "Group"}
    options = {
        "Path": "-path",
        "Name": "-name",
        "IName": "-iname",
        "Type": "-type",
        "User": "-user",
        "UID": "-uid",
        "Group": "-group",
        "GID": "-gid",
        "Size": "-size",
        "DirCount": "-dircount",
        "LastAccess": "-atime",
        "LastModification": "-mtime",
        "LastChange": "-ctime",
        "CreationDate": "-btime",
    }

    option_minutes = {
        "LastAccess": "-amin",
        "LastModification": "-mmin",
        "LastChange": "-cmin",
        "CreationDate": "-bmin",
    }

    if key not in options:
        raise ValueError(f"Unknown key '{key}'")

    if key in keys_strings:
        return [options[key], value]

    parsed_val, kind, unit = parse_unit(value, filter_key=key)

    if key in option_minutes and kind == "time" and unit == "m":
        option = option_minutes[key]
    else:
        option = options[key]

    if key == "Type":
        return [option, parsed_val]

    if key == "Size":
        final = handle_size(parsed_val, kind, operator)
        return [option, final]

    elif key == "DirCount":
        final = handle_dircount(parsed_val, operator)
        return [option, final]

    elif kind == "time" and key in options:
        final = handle_time(parsed_val, operator)
        return [option, final]

    if kind == "date":
        return [option, parsed_val]

    if key in ["UID", "GID"]:
        if kind != "int" and kind != "quantity":
            raise ValueError(f"{key} must be a plain integer, got {kind}")
        return [option, parsed_val]

    return [option, value]

def cmd(cmdline: str) -> str:
    """
    Declare a shell command action.

    Named placeholders like ``{param_name}`` are resolved later against the
    ``parameters`` dict of the enclosing Policy or Rule.  The special
    placeholder ``{}`` is reserved for the filesystem entry path, resolved at
    runtime by the C engine.

    Usage in a config file:
        action = cmd("stat {}")
        action = cmd("archive_tool --level {lvl} {}")
        # with parameters={"lvl": 3}
    """
    if not isinstance(cmdline, str):
        raise TypeError("cmd() expects a string, got "
                        f"{type(cmdline).__name__}")
    return f"cmd:{cmdline}"

def resolve_cmd_action(action: str, parameters: dict) -> str:
    """
    Resolve named placeholders in a ``cmd:`` action string against parameters
    and protect ``{}`` from wordexp brace expansion.

    This is called by Policy/Rule constructors once both ``action`` and
    ``parameters`` are known.  Non-cmd actions are returned unchanged.

    :raises ValueError: if a ``{name}`` placeholder remains unresolved after
                        substitution (i.e. it was not provided in parameters).
    """
    if not action or not action.startswith("cmd:"):
        return action

    cmdline = action[len("cmd:"):]

    # Substitute named parameters
    for name, value in (parameters or {}).items():
        cmdline = cmdline.replace(f"{{{name}}}", str(value))

    # Protect the path placeholder from wordexp brace expansion
    cmdline = cmdline.replace("{}", "'{}'")

    # Detect any remaining {name} placeholders not covered by parameters
    unresolved = re.findall(r'\{[^}\']+\}', cmdline)
    if unresolved:
        raise ValueError(
            f"cmd action has unresolved placeholders {unresolved}. "
            f"Add them to the 'parameters' dict of the Policy or Rule."
        )

    return f"cmd:{cmdline}"

def normalize_action(action):
    """
    Normalize an action to a prefixed string for the C policy engine.

    Rules:
    - If action is a Python callable, returns "py:<function_name>".
    - If action is a string without ':' → common:<string>
    - Otherwise raises TypeError or ValueError.
    - Lambda functions are forbidden.
    """
    if callable(action):
        name = getattr(action, '__name__', None)
        module = getattr(action, '__module__', None)

        if not name:
            raise ValueError("Cannot determine function name for action")

        if name == "<lambda>":
            raise ValueError(
                "Lambda functions cannot be used as actions. "
                "Use a named function defined with 'def'."
            )

        # Encode as "py:<module>:<funcname>" so the C layer can locate
        # the function in sys.modules rather than searching __main__.
        if module and module != "__main__":
            return f"py:{module}:{name}"
        return f"py:{name}"

    if isinstance(action, str):
        if ':' not in action:
            return f"common:{action}"

        if action.startswith("cmd:"):
            return action

        # Accept "<ext>:<builtin>" for extension-namespaced actions
        # e.g. "lustre:log", "retention:delete"
        prefix, _, builtin = action.partition(':')
        if prefix and builtin in ("log", "delete"):
            return action

        raise ValueError(
            f"Unsupported action format '{action}'."
        )

    raise TypeError(
        f"Action must be a callable or a prefixed string, "
        f"got {type(action).__name__}"
    )

# Parameter names supported by each built-in action, indexed by action
# verb. Single source of truth for parameter validation: keep in sync
# with RbhDeleteParams/RbhLogParams (_fields_) and make_c_parameters()
# in cpython.py, and with struct rbh_delete_params/rbh_log_params in
# robinhood/action.h. The lists are ordered like the structs' fields:
# the ctypes layout must match the C struct, and test_cpython.py
# detects order mismatches too. It cannot be derived from the ctypes
# structs: cpython.py imports this module, and validation must stay
# testable without librobinhood.so.
builtin_action_parameters = {
    "delete": ["remove_empty_parent", "remove_parents_below", "count"],
    "log": ["format", "count", "output"],
}

# Value types carried to the C engine as YAML it can parse back, for
# actions that only use parameters as command placeholders (cmd:) or do
# not consume them at all: yaml.safe_dump() emits them as plain
# scalars, which serialization.c's parse_value_type() accepts. This
# deliberately excludes bytes: they serialize as a tagged !!binary
# block scalar, and the cmd: substitution would inline their Python
# repr (b'...'), so a (decoded) string must be passed instead.
# Other types (datetime, set, ...) are dumped with a YAML tag the
# engine refuses.
# PyYAML looks representers up by exact type: subclasses of the types
# below (IntEnum for int, str subclasses, ...) raise "cannot represent
# an object" at dump time instead of being dumped, so validation
# accepts these types and these types only.
placeholder_parameter_types = (str, bool, int, float)

# Container types allowed in cmd: parameters: yaml.safe_dump()
# represents plain lists, tuples and string-keyed mappings, which the
# engine reads back as sequences and maps. Same exact-type rule as
# above: subclasses (OrderedDict, ...) cannot be dumped.
container_parameter_types = (list, tuple, dict)

# Value types actually delivered to Python actions (py:) as keyword
# arguments. The engine parses int, float and bool as plain scalars,
# i.e. RBH_VT_STRING, so they reach the function as their string
# representation; and rbh_value_to_pyobject() (policyengine/python.c)
# converts no container at all, so bytes, lists, tuples and dicts are
# skipped at run time. Only strings survive the trip with their value
# intact.
python_parameter_types = (str,)

def action_verb(action):
    """
    Extract the built-in verb of a normalized action string.

    Mirrors the classification done by the C policy engine
    (rbh_pe_parse_action): "cmd:..." and "py:..." actions are generic
    (arbitrary parameters), "common:delete", "lustre:log", ... are
    built-in actions identified by their verb.

    Returns:
        the verb (e.g. "delete", "log"), or None for generic actions
    """
    if not action or not isinstance(action, str):
        return None

    if action.startswith(("cmd:", "py:")):
        return None

    return action.split(":", 1)[-1]

def _transportable_base(value):
    """
    Return the parameter type of which value is a subclass instance
    (e.g. int for an IntEnum), or None.

    yaml.safe_dump() looks representers up by exact type: subclasses of
    the supported parameter types raise "cannot represent an object" at
    dump time, even though they pass isinstance checks. The generic
    parameter validation calls this to reject them with a message
    telling to convert the value to a plain type.
    """
    types = placeholder_parameter_types + container_parameter_types

    if type(value) in types:
        return None

    for base in types:
        if isinstance(value, base):
            return base

    return None

def _check_container_identity(name, value, prefix, seen):
    """
    Reject containers used more than once in the same action's
    parameters.

    yaml.safe_dump() emits YAML anchors and aliases for containers it
    has already serialized, and the engine's parser supports neither;
    self-referencing containers would also loop this validation (and
    the dump) forever.

    The empty tuple is exempt, mirroring PyYAML's ignore_aliases():
    CPython shares a single () object, and the dump emits independent
    empty sequences for it, without aliases.
    """
    if type(value) is tuple and not value:
        return

    if id(value) in seen:
        raise ValueError(
            f"{prefix}parameter '{name}': this {type(value).__name__} is "
            f"used more than once (shared or self-referencing): the "
            f"engine cannot parse the YAML aliases the serializer would "
            f"emit; use distinct containers")

    seen.add(id(value))

def _validate_generic_value(name, value, prefix, python, seen):
    # yaml.safe_dump() looks representers up by exact type: subclasses
    # of the supported types (IntEnum for int, OrderedDict for dict, ...)
    # raise "cannot represent an object" at dump time instead of being
    # dumped. Catch them before the isinstance checks below, whichever
    # action kind (cmd: or py:) applies.
    base = _transportable_base(value)
    if base is not None:
        # for Python actions, converting to the plain base type is not
        # enough: only strings are delivered, so point at a string
        if python and base is not str:
            raise ValueError(
                f"{prefix}parameter '{name}': {type(value).__name__} is a "
                f"subclass of {base.__name__} and cannot be serialized; "
                f"Python actions only receive strings: convert it to str")
        raise ValueError(
            f"{prefix}parameter '{name}': {type(value).__name__} is a "
            f"subclass of {base.__name__} and cannot be serialized; "
            f"convert it to a plain {base.__name__}")

    if python:
        if isinstance(value, python_parameter_types):
            return

        if isinstance(value, (bool, int, float)):
            raise ValueError(
                f"{prefix}parameter '{name}': Python actions receive "
                f"{type(value).__name__} values as their string "
                f"representation; pass a string and convert it in the "
                f"action")

        raise ValueError(
            f"{prefix}parameter '{name}': the engine cannot carry "
            f"{type(value).__name__} values to Python actions; only "
            f"strings are delivered")

    # cmd: (or unknown) actions: parameters are command placeholders,
    # anything the engine can parse back is fine
    if value is None or isinstance(value, placeholder_parameter_types):
        return

    if isinstance(value, (list, tuple)):
        _check_container_identity(name, value, prefix, seen)
        for item in value:
            _validate_generic_value(name, item, prefix, python, seen)
        return

    if isinstance(value, dict):
        _check_container_identity(name, value, prefix, seen)
        for key, item in value.items():
            # same exact-type rule as for names: a str subclass cannot
            # be dumped as a mapping key
            if type(key) is not str:
                raise ValueError(f"{prefix}parameter '{name}': mapping keys "
                                 f"must be plain strings, got "
                                 f"{type(key).__name__}")
            _validate_generic_value(f"{name}.{key}", item, prefix, python,
                                    seen)
        return

    raise ValueError(f"{prefix}parameter '{name}': unsupported value type "
                     f"{type(value).__name__} (supported types: str, bool, "
                     f"int, float, None, list, tuple, dict)")

def _validate_generic_parameters(action, parameters, owner):
    """
    Check that generic action parameters can be carried to the C policy
    engine.

    cmd: actions (and unknown built-in verbs, which consume no
    parameter) only substitute the string representation of each
    parameter into the command line: any type the engine can parse
    back is fine, including int, float and bool. Python actions
    (``py:...``) receive the values as keyword arguments read back
    from YAML, and only strings are delivered intact, so anything else
    is rejected with an explanation instead of being silently degraded
    or skipped at run time.

    The parameters mapping itself, its keys and its values must be of
    the exact supported types: subclasses (``IntEnum``,
    ``OrderedDict``, ...) pass isinstance checks but the YAML
    serializer cannot represent them, so they are rejected with a
    message telling to convert them to plain values.
    Containers must not be used more than once: the serializer would
    emit YAML aliases the engine cannot parse. (Parameter names are
    checked by validate_action_parameters, for every action kind.)

    Raises:
        ValueError: if a parameter value cannot be carried
    """
    prefix = f"{owner}: " if owner else ""
    python = isinstance(action, str) and action.startswith("py:")
    seen = set()

    for name, value in parameters.items():
        _validate_generic_value(name, value, prefix, python, seen)

def validate_action_parameters(action, parameters, owner=None):
    """
    Check that parameters are compatible with the action they are attached to.

    Built-in actions (``delete``, ``log``) only accept a fixed set of
    parameter names. Passing any other name is a configuration error and
    raises ValueError instead of silently dropping the parameter.
    Generic actions accept arbitrary parameter names, but their values
    must be of a type the engine can carry: only strings for Python
    actions (everything else is degraded or dropped before reaching the
    callable), any parsable type for cmd() placeholders. Parameters
    themselves, values, names and mapping keys must be of the exact
    supported types: subclasses (IntEnum, OrderedDict, ...) cannot be
    serialized and are rejected.

    Args:
        action: normalized action string (e.g. "common:delete", "cmd:...")
        parameters: dict of parameters attached to the action
        owner: optional context string (e.g. "policy 'foo'") prefixed to
               the error message

    Raises:
        TypeError: if parameters is neither None nor a dict
        ValueError: if a parameter is not supported by the action, or
                    cannot be carried to the C policy engine
    """
    if parameters is None:
        parameters = {}

    if not isinstance(parameters, dict):
        message = f"parameters must be a dict, got {type(parameters).__name__}"
        if owner:
            message = f"{owner}: {message}"
        raise TypeError(message)

    # exact-type rule, same as for the values below: a dict subclass
    # (OrderedDict, ...) passes the isinstance check but yaml.safe_dump()
    # cannot represent it; reject it here with a message telling how to
    # convert it, instead of failing at conversion time with a raw
    # serialization error
    if type(parameters) is not dict:
        message = (f"parameters must be a plain dict, got "
                   f"{type(parameters).__name__}: convert it with "
                   f"dict(parameters)")
        if owner:
            message = f"{owner}: {message}"
        raise ValueError(message)

    # parameter names are checked for every action kind: the built-in
    # branch below sorts and joins them, which would crash with a raw
    # TypeError on non-strings instead of raising a proper error
    for name in parameters:
        if type(name) is not str:
            message = (f"parameter names must be plain strings, "
                       f"got {type(name).__name__}")
            if owner:
                message = f"{owner}: {message}"
            raise ValueError(message)

    verb = action_verb(action)

    if verb in builtin_action_parameters:
        allowed = builtin_action_parameters[verb]
        unsupported = sorted(set(parameters) - set(allowed))
        if unsupported:
            message = (
                f"action '{action}' does not support parameter(s): "
                f"{', '.join(unsupported)}. Supported parameter(s): "
                f"{', '.join(sorted(allowed))}"
            )
            if owner:
                message = f"{owner}: {message}"
            raise ValueError(message)
        return

    _validate_generic_parameters(action, parameters, owner)
