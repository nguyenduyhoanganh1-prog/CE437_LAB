#!/bin/sh
# Build and run all host (PC) tests. From the project root:
#   sh Tests/run_tests.sh [output folder]
# The default output folder is temporary, so nothing is left in the project.
set -u
cd "$(dirname "$0")/.." || exit 1
OUT="${1:-$(mktemp -d)}"
mkdir -p "$OUT"
FAILED=0
NAMES=""
rm -f "$OUT"/test_*.pass "$OUT"/test_*.log

# The real FatFs of the project, on a disk in RAM. __STM32F4_SD_H hides the
# generated card driver, which needs the HAL. The ST part has an unused parameter.
FATFS=Middlewares/Third_Party/FatFs/src
FATFS_FLAGS="-I$FATFS -IFATFS/Target -D__STM32F4_SD_H -Wno-unused-parameter"
FATFS_SOURCES="Tests/ram_disk.c $FATFS/ff.c $FATFS/diskio.c $FATFS/ff_gen_drv.c"
EXTRA_SOURCES=""

# run <test name> <firmware modules...>   All tests run at the same time.
run() {
    name="$1"
    shift
    sources="Tests/$name.c $EXTRA_SOURCES"
    for module in "$@"; do
        sources="$sources Core/Src/$module.c"
    done
    NAMES="$NAMES $name"
    # shellcheck disable=SC2086 # The file names contain no blanks.
    {
        gcc -std=c11 -Wall -Wextra -Werror ${EXTRA_CFLAGS:-} -ITests/fakes -ICore/Inc -ITests \
            $FATFS_FLAGS $sources -o "$OUT/$name.exe" && "$OUT/$name.exe" && : > "$OUT/$name.pass"
    } > "$OUT/$name.log" 2>&1 &
}


run test_signal sample_queue signal_filter record perf
run test_adc_port adc_port sample_queue perf
run test_sd_disk sd_disk
run test_uart_port uart_port
run test_lcd_port lcd_port
run test_rtt_term rtt_term
EXTRA_SOURCES="$FATFS_SOURCES"
run test_storage storage_port record signal_filter perf
run test_lab2 lab2_app sample_queue signal_filter record perf storage_port console display_port \
    lcd_graph lcd_text lcd_panel lcd_font16 diag_log app_timing

wait
for name in $NAMES; do
    printf '%-16s ' "$name"
    cat "$OUT/$name.log"
    [ -f "$OUT/$name.pass" ] || FAILED=1
done

[ "$FAILED" -eq 0 ] && echo "ALL TESTS PASSED" || echo "SOME TESTS FAILED"
exit "$FAILED"
