/**
 * @file  host_fakes.c
 * @brief Flash, board and UART of the host tests.
 */
#include "host_fakes.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "app_error.h"
#include "board.h"
#include "crc32.h"
#include "fw_image.h"
#include "rtt_term.h"
#include "uart_port.h"

#define LOG_SIZE (4U * 1024U * 1024U)

static uint8_t s_flash[FLASH_AREA_COUNT][FLASH_MAP_SLOT_SIZE];
static uint32_t s_erases[FLASH_AREA_COUNT];
static uint32_t s_cut = FAKE_NO_CUT;
static uint32_t s_operations;

uint32_t g_fake_now_ms;
const char *g_fake_reset_cause = "POR";
bool g_fake_key;
bool g_fake_reset;
bool g_fake_watchdog;
uint32_t g_fake_started;
fw_slot_t g_fake_running = FW_SLOT_NONE;
char g_fake_log[LOG_SIZE];
bool g_fake_echo;
static size_t s_log_length;

/* ---------- Flash ---------- */

uint32_t flash_port_size(flash_area_t area)
{
    return (area <= FLASH_AREA_META1) ? FLASH_MAP_META_SIZE : FLASH_MAP_SLOT_SIZE;
}

const uint8_t *flash_port_data(flash_area_t area) { return s_flash[area]; }
uint8_t *fake_flash_data(flash_area_t area) { return s_flash[area]; }
uint32_t fake_flash_operations(void) { return s_operations; }
uint32_t fake_flash_erases(flash_area_t area) { return s_erases[area]; }
bool fake_flash_power_failed(void) { return s_operations > s_cut; }

void fake_flash_reset(void)
{
    (void)memset(s_flash, 0xFF, sizeof(s_flash));
    (void)memset(s_erases, 0, sizeof(s_erases));
    fake_flash_cut_after(FAKE_NO_CUT);
}

void fake_flash_cut_after(uint32_t operations)
{
    s_cut = operations;
    s_operations = 0U;
}

app_error_t flash_port_erase(flash_area_t area)
{
    s_operations++;
    if (fake_flash_power_failed()) {
        if (s_operations == (s_cut + 1U)) { /* Interrupted half way. */
            (void)memset(s_flash[area], 0xFF, flash_port_size(area) / 2U);
        }
        return APP_ERR_HAL;
    }
    (void)memset(s_flash[area], 0xFF, flash_port_size(area));
    s_erases[area]++;
    g_fake_now_ms += FAKE_ERASE_MS;
    return APP_OK;
}

app_error_t flash_port_write(flash_area_t area, uint32_t offset, const uint8_t *data,
                             uint32_t length)
{
    const uint32_t size = flash_port_size(area);

    if ((length == 0U) || ((offset % 4U) != 0U) || ((length % 4U) != 0U) || (offset > size) ||
        (length > (size - offset))) {
        return APP_ERR_PARAM;
    }
    for (uint32_t i = 0U; i < length; i += 4U) {
        s_operations++;
        if (fake_flash_power_failed()) {
            return APP_ERR_HAL;
        }
        for (uint32_t k = 0U; k < 4U; k++) {
            s_flash[area][offset + i + k] &= data[i + k];
        }
    }
    return (memcmp(&s_flash[area][offset], data, length) == 0) ? APP_OK : APP_ERR_HAL;
}

/* ---------- Board ---------- */

uint32_t board_now_ms(void) { return g_fake_now_ms; }
const char *board_take_reset_cause(void) { return g_fake_reset_cause; }
bool board_recovery_key_pressed(void) { return g_fake_key; }
void board_show(fw_slot_t running, bool pending) { (void)running; (void)pending; }
fw_slot_t board_running_slot(void) { return g_fake_running; }
uint32_t board_clock_hz(void) { return 168000000U; }
void board_watchdog_start(void) { g_fake_watchdog = true; }
void board_watchdog_refresh(void) {}
void board_reset(void) { g_fake_reset = true; }
void board_start_image(uint32_t vectors) { g_fake_started = vectors; }

/* ---------- UART ---------- */

app_error_t uart_port_write(const char *text, size_t length)
{
    if ((s_log_length + length + 1U) > LOG_SIZE) {
        s_log_length = 0U;
    }
    (void)memcpy(&g_fake_log[s_log_length], text, length);
    s_log_length += length;
    g_fake_log[s_log_length] = '\0';
    if (g_fake_echo) {
        (void)fwrite(text, 1U, length, stdout);
        (void)fflush(stdout);
    }
    return APP_OK;
}

static const char *s_typed = "";

void fake_uart_type(const char *text) { s_typed = text; }

app_error_t uart_port_read(uint8_t *byte)
{
    if (*s_typed == '\0') {
        return APP_ERR_EMPTY;
    }
    *byte = (uint8_t)*s_typed++;
    return APP_OK;
}
void uart_port_poll(void) {}
app_error_t rtt_term_write(const char *text, size_t length) { (void)text; (void)length; return APP_OK; }
app_error_t rtt_term_read(uint8_t *byte) { (void)byte; return APP_ERR_EMPTY; }

void fake_log_clear(void)
{
    s_log_length = 0U;
    g_fake_log[0] = '\0';
}

bool fake_log_has(const char *text) { return strstr(g_fake_log, text) != NULL; }

/* ---------- Images ---------- */

void fake_image_seal(uint8_t *image)
{
    fw_image_header_t header = fw_image_header(image);

    if (header.payload_size <= (FLASH_MAP_SLOT_SIZE - FLASH_MAP_HEADER_SIZE)) {
        header.payload_crc =
            crc32_update(0U, &image[FLASH_MAP_HEADER_SIZE], header.payload_size);
    }
    header.header_crc = fw_image_header_crc(&header);
    (void)memcpy(image, &header, sizeof(header));
}

uint32_t fake_image(uint8_t *image, fw_slot_t slot, uint32_t version, uint32_t payload_size,
                    uint32_t flags)
{
    const uint32_t start = flash_map_slot_address(slot) + FLASH_MAP_HEADER_SIZE;
    const uint32_t vectors[2] = {FLASH_MAP_RAM_END, (start + 0x188U) | 1U};
    fw_image_header_t header = {
        .magic = FW_IMAGE_MAGIC,
        .header_version = FW_IMAGE_HEADER_VERSION,
        .header_size = FLASH_MAP_HEADER_SIZE,
        .load_address = flash_map_slot_address(slot),
        .fw_version = version,
        .payload_size = payload_size,
        .flags = flags,
        .signature = "CE437-LAB5-DEMO",
    };

    (void)memset(image, 0xFF, FLASH_MAP_HEADER_SIZE);
    (void)memcpy(image, &header, sizeof(header));
    for (uint32_t i = 0U; i < payload_size; i++) {
        image[FLASH_MAP_HEADER_SIZE + i] = (uint8_t)((i * 7U) + version);
    }
    (void)memcpy(&image[FLASH_MAP_HEADER_SIZE], vectors, sizeof(vectors));
    fake_image_seal(image);
    return FLASH_MAP_HEADER_SIZE + payload_size;
}
