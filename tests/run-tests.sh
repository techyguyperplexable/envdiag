#!/bin/sh

set -eu

if [ "${ENVDIAG_BIN:-}" ]; then
    BIN=$ENVDIAG_BIN
else
    HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
    BIN=$(CDPATH= cd -- "$HERE/.." && pwd)/envdiag
fi

TMPDIR=${TMPDIR:-/tmp}
WORK=$(mktemp -d "$TMPDIR/envdiag_tests.XXXXXX")

cleanup() {
    rm -rf "$WORK"
}
trap cleanup EXIT INT TERM

fail() {
    printf 'not ok - %s\n' "$1" >&2
    exit 1
}

pass() {
    printf 'ok - %s\n' "$1"
}

# POSIX sh only. Build chroots are already annoying enough.

assert_contains() {
    file=$1
    pattern=$2
    label=$3

    if ! grep -F -- "$pattern" "$file" >/dev/null 2>&1; then
        printf '--- %s ---\n' "$file" >&2
        sed -n '1,200p' "$file" >&2
        fail "$label"
    fi
}

assert_not_contains() {
    file=$1
    pattern=$2
    label=$3

    if grep -F -- "$pattern" "$file" >/dev/null 2>&1; then
        printf '--- %s ---\n' "$file" >&2
        sed -n '1,200p' "$file" >&2
        fail "$label"
    fi
}

"$BIN" --version >"$WORK/version.out"
assert_contains "$WORK/version.out" "envdiag" "version output contains program name"
assert_contains "$WORK/version.out" "0.0.2" "version output contains release"
assert_contains "$WORK/version.out" "Made by josh :)" "version output contains Josh title"
pass "version"

"$BIN" explain PATH >"$WORK/explain_path.out"
assert_contains "$WORK/explain_path.out" "Command search path, split by colons" "explain PATH includes built in text"
pass "explain PATH"

env -i PATH=/usr/bin:/bin HOME=/tmp SECRET_TOKEN=abc "$BIN" capture --format dump >"$WORK/redacted.dump"
assert_contains "$WORK/redacted.dump" "envdiag_capture_v1" "dump has header"
assert_contains "$WORK/redacted.dump" "SECRET_TOKEN" "dump contains sensitive variable name"
assert_contains "$WORK/redacted.dump" "sensitive,redacted" "dump marks sensitive variable redacted"
assert_not_contains "$WORK/redacted.dump" "abc" "redacted dump does not leak sensitive value"
pass "capture dump redacts sensitive values"

env -i PATH=/usr/bin:/bin HOME=/tmp SECRET_TOKEN=abc "$BIN" capture --format dump --no-redact >"$WORK/unredacted.dump"
assert_contains "$WORK/unredacted.dump" "abc" "no redact dump includes original sensitive value"
pass "capture dump no redact"

env -i PATH=/usr/bin:/bin HOME=/tmp FOO=one "$BIN" capture --format dump --no-redact >"$WORK/left.dump"
env -i PATH=/usr/bin:/bin HOME=/tmp FOO=two BAR=three "$BIN" capture --format dump --no-redact >"$WORK/right.dump"
set +e
"$BIN" diff --no-redact "$WORK/left.dump" "$WORK/right.dump" >"$WORK/diff.out"
DIFF_RC=$?
set -e
if [ "$DIFF_RC" -ne 1 ]; then
    fail "diff returns 1 when differences are present"
fi
assert_contains "$WORK/diff.out" "+ BAR=three" "diff reports added variable"
assert_contains "$WORK/diff.out" "~ FOO: one -> two" "diff reports changed variable"
pass "diff"

"$BIN" run --profile cron --dry-run --print-env -- /usr/bin/env >"$WORK/run_cron.out"
assert_contains "$WORK/run_cron.out" "profile: cron" "run dry run reports profile"
assert_contains "$WORK/run_cron.out" "PATH=/usr/bin:/bin" "cron profile has cron PATH"
assert_contains "$WORK/run_cron.out" "SHELL=/bin/sh" "cron profile has shell"
pass "run dry run cron profile"

"$BIN" run --profile minimal --set FOO=bar -- /usr/bin/printenv FOO >"$WORK/run_printenv.out"
if [ "$(cat "$WORK/run_printenv.out")" != "bar" ]; then
    fail "run executes command with overridden environment"
fi
pass "run executes command"

"$BIN" sandbox --dry-run -- /usr/bin/env >"$WORK/sandbox_native.out"
assert_contains "$WORK/sandbox_native.out" "envdiag sandbox - Made by josh :)" "sandbox dry run emits title"
assert_contains "$WORK/sandbox_native.out" "engine: native" "sandbox auto dry run picks native"
assert_contains "$WORK/sandbox_native.out" "PATH=/usr/bin:/bin" "sandbox minimal profile has PATH"
pass "sandbox dry run native"

"$BIN" sandbox --dry-run --engine docker --image debian:trixie --no-network -- /bin/true >"$WORK/sandbox_docker.out"
assert_contains "$WORK/sandbox_docker.out" "engine: docker" "sandbox docker dry run reports docker"
assert_contains "$WORK/sandbox_docker.out" "image: debian:trixie" "sandbox docker dry run reports image"
assert_contains "$WORK/sandbox_docker.out" "network: off" "sandbox docker dry run reports no network"
pass "sandbox dry run docker"

"$BIN" sandbox --dry-run --engine lxc --container envbox -- /bin/true >"$WORK/sandbox_lxc.out"
assert_contains "$WORK/sandbox_lxc.out" "engine: lxc" "sandbox lxc dry run reports lxc"
assert_contains "$WORK/sandbox_lxc.out" "container: envbox" "sandbox lxc dry run reports container"
pass "sandbox dry run lxc"

set +e
"$BIN" sandbox --dry-run --engine lxc --container envbox --no-network -- /bin/true >"$WORK/sandbox_lxc_nonet.out" 2>"$WORK/sandbox_lxc_nonet.err"
SANDBOX_LXC_NONET_RC=$?
set -e
if [ "$SANDBOX_LXC_NONET_RC" -ne 2 ]; then
    fail "sandbox rejects lxc no network"
fi
assert_contains "$WORK/sandbox_lxc_nonet.err" "cannot switch network off" "sandbox explains lxc network limit"
pass "sandbox rejects lxc no network"

"$BIN" which sh >"$WORK/which.out"
assert_contains "$WORK/which.out" "sh" "which reports command name"
assert_contains "$WORK/which.out" "/sh" "which finds sh in PATH"
pass "which"

set +e
"$BIN" which /no/such/envdiag_command >"$WORK/which_missing.out" 2>"$WORK/which_missing.err"
WHICH_MISSING_RC=$?
set -e
if [ "$WHICH_MISSING_RC" -ne 1 ]; then
    fail "which returns 1 for a missing direct path"
fi
assert_contains "$WORK/which_missing.out" "not found" "which reports missing direct path"
pass "which missing direct path"

"$BIN" doctor sh >"$WORK/doctor.out"
assert_contains "$WORK/doctor.out" "envdiag doctor" "doctor emits header"
assert_contains "$WORK/doctor.out" "score:" "doctor emits total score"
assert_contains "$WORK/doctor.out" "Command lookup" "doctor includes command lookup"
pass "doctor"

printf 'all tests passed\n'
