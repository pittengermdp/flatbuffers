#!/bin/bash
#
# Lints the Go in this repository with golangci-lint and the repository's
# .golangci.yml, which is LiftCloud's lab configuration without its
# LiftCloud-only parts:
#
#   1. the runtime, go/;
#   2. the code `flatc --go` generates, from a probe module generated into a
#      temporary directory (example.com/lintprobe, standing in for a
#      consumer's own module) from the test schemas.
#
# golangci-lint skips a file whose header says "Code generated ... DO NOT
# EDIT." unless the configuration sets `exclusions.generated: disable`, which
# .golangci.yml does; without that the generated code would not be linted.
#
# Usage: scripts/lint-go.sh [--flatc PATH] [--keep-probe DIR]
#                           [--only LINTERS] [--generated-only]
#
#   --flatc PATH      the flatc to generate the probe with. Default: $FLATC,
#                     then ./flatc, build/flatc, Release/flatc, then PATH.
#   --keep-probe DIR  generate the probe into DIR (emptied first) and leave it
#                     there, instead of a temporary directory removed on exit.
#   --only LINTERS    run only these linters (comma separated, for example
#                     "gci,wsl_v5"), to check one kind of finding at a time.
#   --generated-only  skip the runtime in go/ and lint only the generated code.
#
# Needs golangci-lint v2 and Go. CI pins golangci-lint v2.16.0.

set -euo pipefail

want_lint_version=2.16.0
probe_module=example.com/lintprobe

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
flatc=${FLATC:-}
keep_probe=
only=
generated_only=false

while [[ $# -gt 0 ]]; do
    case $1 in
        --flatc)
            flatc=${2:?--flatc needs a path}
            shift 2
            ;;
        --keep-probe)
            keep_probe=${2:?--keep-probe needs a directory}
            shift 2
            ;;
        --only)
            only=${2:?--only needs a comma separated list of linters}
            shift 2
            ;;
        --generated-only)
            generated_only=true
            shift
            ;;
        -h | --help)
            sed -n '2,/^set -euo/p' "${BASH_SOURCE[0]}" | sed '$d'
            exit 0
            ;;
        *)
            echo "lint-go.sh: unknown argument: $1" >&2
            exit 2
            ;;
    esac
done

if [[ -z ${flatc} ]]; then
    for candidate in "${root}/flatc" "${root}/build/flatc" "${root}/Release/flatc"; do
        if [[ -x ${candidate} ]]; then
            flatc=${candidate}
            break
        fi
    done
fi
if [[ -z ${flatc} ]]; then
    flatc=$(command -v flatc || true)
fi
if [[ -z ${flatc} || ! -x ${flatc} ]]; then
    echo "lint-go.sh: no flatc found; build one or pass --flatc PATH" >&2
    exit 2
fi

# The generator runs from tests/, so every path it is given must be absolute.
flatc=$(cd "$(dirname "${flatc}")" && pwd)/$(basename "${flatc}")

if ! command -v golangci-lint > /dev/null; then
    echo "lint-go.sh: golangci-lint not found; install v${want_lint_version}" >&2
    exit 2
fi
lint_version=$(golangci-lint version --short 2> /dev/null || golangci-lint --version)
if [[ ${lint_version} != *"${want_lint_version}"* ]]; then
    echo "lint-go.sh: warning: golangci-lint is not v${want_lint_version} (${lint_version})" >&2
fi

if [[ -n ${keep_probe} ]]; then
    mkdir -p "${keep_probe}"
    probe=$(cd "${keep_probe}" && pwd)
    rm -rf "${probe:?}"
    mkdir -p "${probe}"
else
    probe=$(mktemp -d "${TMPDIR:-/tmp}/flatbuffers-lint-go.XXXXXX")
    trap 'rm -rf "${probe:?}"' EXIT
fi

cat > "${probe}/go.mod" << MOD
module ${probe_module}

go 1.27.0

require github.com/google/flatbuffers v0.0.0-00010101000000-000000000000

replace github.com/google/flatbuffers => ${root}
MOD

# Every option path of the Go generator that changes what it writes: the
# Object API, canonical JSON (--go-json, with int64 as strings), and the module
# name that qualifies imports between generated packages.
gen=("${flatc}" --go --gen-object-api --go-module-name "${probe_module}" -o "${probe}")
gen_json=("${gen[@]}" --go-json)

cd "${root}/tests"
"${gen[@]}" -I include_test monster_test.fbs optional_scalars.fbs
"${gen[@]}" required_strings.fbs shared_union_type.fbs keyword_test.fbs
"${gen[@]}" deprecated_required_test.fbs rust_namer_test.fbs
"${gen[@]}" go_namespace_shadow_test/x.fbs go_namespace_shadow_test/shadow.fbs
"${gen_json[@]}" map_set_test.fbs
"${gen_json[@]}" lint_wide_test.fbs
# Tables and unions on either side of the sizes where the generator has to
# split a function to stay inside the complexity and length limits.
"${gen_json[@]}" lint_sweep_test.fbs
"${gen_json[@]}" --json-int64-as-string canonical_json_test.fbs canonical_json_include.fbs \
    canonical_json_edge.fbs canonical_json_edge_value.fbs

gofmt -w "${probe}"
(cd "${probe}" && GOWORK=off go build ./...)

status=0

# lint_dir DIR TARGET: lint TARGET inside DIR with the repository's config. With
# --only, gci is a formatter in golangci-lint v2 and cannot be named in
# --enable-only, so it is checked with "golangci-lint fmt --diff" instead.
lint_dir() {
    local dir=$1 target=$2 linters=",${only}," formatter=false rc=0 diff

    if [[ ${linters} == *,gci,* ]]; then
        formatter=true
        linters=${linters/,gci,/,}
    fi
    linters=${linters#,}
    linters=${linters%,}

    if [[ -z ${only} || -n ${linters} ]]; then
        local args=(--allow-parallel-runners --config "${root}/.golangci.yml")
        if [[ -n ${linters} ]]; then
            args+=(--enable-only "${linters}")
        fi
        (cd "${dir}" && GOWORK=off golangci-lint run "${args[@]}" "${target}") || rc=1
    fi

    if [[ ${formatter} == true ]]; then
        diff=$(cd "${dir}" && GOWORK=off golangci-lint fmt --diff --config "${root}/.golangci.yml" "${target}")
        if [[ -n ${diff} ]]; then
            printf '%s\n' "${diff}" | head -60
            echo "gci: the imports are not grouped the way the config wants" >&2
            rc=1
        fi
    fi

    return "${rc}"
}

if [[ ${generated_only} == false ]]; then
    echo "== golangci-lint: go/ (the runtime)"
    lint_dir "${root}" ./go/... || status=1
fi

echo "== golangci-lint: code generated by flatc --go (${probe})"
lint_dir "${probe}" ./... || status=1

if [[ ${status} -eq 0 ]]; then
    echo "OK: Go lint passed."
else
    echo "KO: Go lint failed." >&2
fi
exit "${status}"
