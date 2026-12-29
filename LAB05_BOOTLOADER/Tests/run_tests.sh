#!/bin/sh
# Build and run all host (PC) tests. From the folder LAB05_BOOTLOADER:
#   sh Tests/run_tests.sh [output folder]
# The default output folder is temporary, so nothing is left in the project.
set -u
cd "$(dirname "$0")/.." || exit 1
OUT="${1:-$(mktemp -d)}"
mkdir -p "$OUT"
FAILED=0
NAMES=""
C=Common/Src
BOOT=LAB05_BOOT/Core/Src
APP=LAB05_APP/Core/Src
CORE="$C/crc32.c $C/fw_image.c $C/fw_reason.c $C/metadata.c"
SYSTEM="$CORE $C/update_manager.c $C/update_cli.c $C/diag_log.c $C/app_timing.c \
$BOOT/boot_app.c $BOOT/boot_logic.c $APP/app_main.c $APP/selftest.c"
FAKES=Tests/fakes/host_fakes.c

# build <name> <sources...>
build() {
    name="$1"
    shift
    gcc -std=c11 -Wall -Wextra -Werror ${EXTRA_CFLAGS:-} -ITests/fakes -ITests -ICommon/Inc \
        -ILAB05_BOOT/Core/Inc -ILAB05_APP/Core/Inc "Tests/$name.c" "$@" -o "$OUT/$name.exe"
}

# run <name> <sources...>   All tests run at the same time; each leaves its exit code.
run() {
    NAMES="$NAMES $1"
    {
        build "$@" && "$OUT/$1.exe"
        echo "$?" > "$OUT/$1.status"
    } > "$OUT/$1.log" 2>&1 &
}

# shellcheck disable=SC2086 # The file names contain no blanks.
{
    run test_fw_image $CORE $FAKES
    run test_metadata $CORE $FAKES
    run test_boot_logic $BOOT/boot_logic.c
    run test_lab5 $SYSTEM $FAKES
    run test_uart_port $C/uart_port.c
    run test_rtt_term $C/rtt_term.c
    NAMES="$NAMES test_tools"
    {
        build simulator $SYSTEM $FAKES && python Tests/test_tools.py "$OUT/simulator.exe"
        echo "$?" > "$OUT/test_tools.status"
    } > "$OUT/test_tools.log" 2>&1 &
}

wait
for name in $NAMES; do
    printf '%-16s ' "$name"
    cat "$OUT/$name.log"
    [ "$(cat "$OUT/$name.status")" = "0" ] || FAILED=1
done

[ "$FAILED" -eq 0 ] && echo "ALL TESTS PASSED" || echo "SOME TESTS FAILED"
exit "$FAILED"
