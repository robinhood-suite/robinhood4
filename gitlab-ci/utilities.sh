#!/bin/bash

GREEN='\033[0;32m'
ORANGE='\033[38;2;255;165;0m'
RED='\033[0;31m'
LIGHT_BLUE='\033[1;34m'
NC='\033[0m'

is_set() {
    ! [[ -z "${!1+x}" ]];
}

_msg() {
    if is_set cmd_prefix ; then
        echo -e "${GREEN}${cmd_prefix} $@ ${NC}"
    else
        echo -e "${GREEN}+ $@ ${NC}"
    fi
}

cmd() {
    _msg "$@"
    eval "$@"
}

_warn() {
    echo -e "${ORANGE}$@${NC}"
}

_err() {
    echo -e "${RED}$@${NC}"
}

_err_cat() {
    echo -e "${RED}"
    cat $1
    echo -e "${NC}"
}

_cat_red() {
    _err_cat $1
}

_cat_green() {
    echo -e "${GREEN}"
    cat $1
    echo -e "${NC}"
}

require_env() {
    if ! is_set $1 ; then
        _err error: required environment variable is not set: $1
        exit 1
    fi
}

# Functions for adding custom sections to outputs in Gitlab
section_start () {
    local section_title="${1}"
    local section_description="${2:-$section_title}"
    local collapsed="${3:-true}"

    echo -e "${LIGHT_BLUE}"
    printf '\e[0Ksection_start:%d:%s[collapsed=%s]\r\e[0K%s\n' "$(date +%s)" \
        "$section_title" "$collapsed" "$section_description"
    echo -e "${NC}"
}

section_end () {
    local section_title="${1}"

    printf '\e[0Ksection_end:%d:%s\r\e[0K\n' "$(date +%s)" "$section_title"
}
