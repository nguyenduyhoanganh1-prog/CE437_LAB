#!/bin/sh
# Build and run all host (PC) tests. From the project root:
#   sh Tests/run_tests.sh [output folder]
# The default output folder is temporary, so nothing is left in the project.
set -u
cd "$(dirname "$0")/.." || exit 1
OUT="${1:-$(mktemp -d)}"
mkdir -p "$OUT"
FAILED=0

# run <test name> <firmware modules...>
run() {
    name="$1"
    shift
    sources="Tests/$name.c"
    for module in "$@"; do
        sources="$sources Core/Src/$module.c"
    done
    printf '%-16s ' "$name"
    # shellcheck disable=SC2086 # The file names contain no blanks.
    if gcc -std=c11 -Wall -Wextra -Werror ${EXTRA_CFLAGS:-} -ITests/fakes -ICore/Inc -ITests \
        $sources -o "$OUT/$name.exe" && "$OUT/$name.exe"; then
        :
    else
        FAILED=1
    fi
}

run test_can_tp can_tp
run test_uds uds did_adc sec_access uds_server uds_client
run test_cli cli_parser
run test_can_port can_port frame_queue
run test_can_guard can_guard app_timing
run test_uart_port uart_port
run test_lcd_port lcd_port
run test_rtt_term rtt_term
run test_display display lcd_text lcd_panel lcd_font16 app_timing did_adc uds
run test_system can_tp uds did_adc sec_access uds_server uds_client cli_parser can_guard \
    frame_queue app_timing diag_log diag_link ecu_app tester_app bus_monitor console rtt_term

[ "$FAILED" -eq 0 ] && echo "ALL TESTS PASSED" || echo "SOME TESTS FAILED"
exit "$FAILED"
