/**
 * @file  simulator.c
 * @brief The whole device on the PC: commands on stdin, log on stdout.
 *
 * Tests/test_tools.py and "update_client.py --sim" talk to it like to the kit. The
 * Flash is empty at the start; a reset really runs the boot manager again.
 */
#include <stdio.h>
#include <windows.h>

#include "app_main.h"
#include "boot_app.h"
#include "fw_image.h"
#include "host_fakes.h"
#include "update_cli.h"

#define WATCHDOG_MS (200U) /* Short, so the tests stay fast. */

static void start_device(void)
{
    g_fake_reset = false;
    g_fake_started = 0U;
    g_fake_running = FW_SLOT_NONE;
    boot_app_init();
    if (g_fake_started == 0U) {
        return;
    }
    g_fake_running = (g_fake_started < FLASH_MAP_SLOT_B_ADDRESS) ? FW_SLOT_A : FW_SLOT_B;
    if ((fw_image_header(flash_port_data((g_fake_running == FW_SLOT_A) ? FLASH_AREA_SLOT_A
                                                                      : FLASH_AREA_SLOT_B)).flags &
         FW_IMAGE_FLAG_HANG) != 0U) {
        Sleep(WATCHDOG_MS);
        g_fake_reset_cause = "IWDG";
        g_fake_reset = true;
        return;
    }
    app_main_init();
}

int main(void)
{
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    const DWORD start = GetTickCount();

    g_fake_echo = true;
    fake_flash_reset();
    start_device();
    for (;;) {
        DWORD waiting = 0U;

        g_fake_now_ms = GetTickCount() - start;
        if (!PeekNamedPipe(input, NULL, 0U, NULL, &waiting, NULL)) {
            return 0; /* The PC side has closed the pipe. */
        }
        for (; waiting > 0U; waiting--) {
            char character;
            DWORD count;

            if (!ReadFile(input, &character, 1U, &count, NULL) || (count == 0U)) {
                return 0;
            }
            update_cli_feed(character, g_fake_now_ms);
        }
        if (g_fake_running == FW_SLOT_NONE) {
            if (!g_fake_reset) {
                boot_app_process();
            }
        } else if (!g_fake_reset) {
            app_main_process();
        }
        if (g_fake_reset) {
            if (g_fake_reset_cause[0] != 'I') {
                g_fake_reset_cause = "SOFT";
            }
            start_device();
            if (!g_fake_reset) {
                g_fake_reset_cause = "SOFT";
            }
        }
        Sleep(1U);
    }
}
