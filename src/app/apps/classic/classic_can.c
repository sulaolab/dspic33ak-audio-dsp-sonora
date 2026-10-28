#include "app_specific_config_defs.h"
#include "classic_can.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "board/clock/sonora_clock.h"
#include "nora_canfd.h"
#include "nora_canfd_isr.h"
#include "nora_canfd_node.h"
#include "nora_clock.h"
#include "nora_gpio.h"
#include "nora_pps.h"
#include "timer_app.h"

#if SONORA_APP_IS_CLASSIC && (APP_TARGET == APP_TARGET_AK512)

/* Curiosity Platform + dsPIC33AK512MPS512 GP DIM wiring (DS70005562/DS70005563). */
#define CLASSIC_CAN_TX_RP       ((nora_gpio_rp_t)62u) /* DIM P88: RD13 -> ATA6563 TXD */
#define CLASSIC_CAN_RX_RP       ((nora_gpio_rp_t)60u) /* DIM P90: RD11 <- ATA6563 RXD */
#define CLASSIC_CAN_STBY_PIN    NORA_GPIO_PIN(NORA_GPIO_PORT_D, 14u) /* DIM P86, high=standby */

#define CLASSIC_CAN_DEFAULT_ID  (0x123u)
#define CLASSIC_CAN_MAX_STD_ID  (0x7FFu)
#define CLASSIC_CAN_PERIOD_MS   (2000u)
#define CLASSIC_CAN_TIMEOUT_MS  (10u)
#define CLASSIC_CAN_BITRATE     (500000u)
#define CLASSIC_CAN_LOG_BYTES   (8u)

static uint32_t s_msg_ram[NORA_CANFD_MSG_RAM_WORDS] __attribute__((aligned(4)));
static bool s_enabled;
static bool s_boot_off_ok;
static uint32_t s_last_tx_ms;
static uint32_t s_tx_count;
static uint32_t s_rx_count;
static bool s_periodic_tx_enabled;
static uint16_t s_tx_id;
static uint16_t s_rx_id;
static nora_canfd_status_t s_last_error = NORA_CANFD_OK;

static void classic_can_restore_defaults(bool periodic_tx_enabled)
{
    s_periodic_tx_enabled = periodic_tx_enabled;
    s_tx_id = CLASSIC_CAN_DEFAULT_ID;
    s_rx_id = CLASSIC_CAN_DEFAULT_ID;
}

static bool classic_can_set_standby(bool standby)
{
    const nora_gpio_config_t config = {
        .dir = NORA_GPIO_DIR_OUTPUT,
        .pull = NORA_GPIO_PULL_NONE,
        .analog = false,
        .open_drain = false,
        .initial_high = standby,
    };

    return nora_gpio_config(CLASSIC_CAN_STBY_PIN, &config);
}

static void classic_can_fail_safe_off(void)
{
    /* Disconnect from the bus first. Keep the transceiver in standby even if
     * controller teardown reports a failure. */
    (void)classic_can_set_standby(true);
    (void)nora_canfd_deinit(NORA_CANFD_INST_1);
    (void)nora_canfd_module_enable(NORA_CANFD_INST_1, false);
    s_enabled = false;
}

static nora_canfd_status_t classic_can_controller_init(nora_canfd_mode_t mode)
{
    const nora_canfd_config_t config = {
        .can_clk_hz = SONORA_CLOCK_CAN_FCAN_HZ,
        .nominal_bps = CLASSIC_CAN_BITRATE,
        /* Required by the shared timing API even though Classic CAN has no
         * separate data phase. Keep it equal to the nominal rate. */
        .data_bps = CLASSIC_CAN_BITRATE,
        .sample_pct = 80u,
        .brs = false,
        .mode = mode,
        .timeout_ms = CLASSIC_CAN_TIMEOUT_MS,
        .get_ms = GetTicks,
        .msg_ram = s_msg_ram,
        .msg_ram_size = (uint16_t)sizeof(s_msg_ram),
    };

    return nora_canfd_init(NORA_CANFD_INST_1, &config);
}

static void classic_can_build_frame(uint8_t seed, nora_canfd_frame_t *frame)
{
    memset(frame, 0, sizeof(*frame));
    frame->id = s_tx_id;
    frame->fd = false;
    frame->brs = false;
    frame->len = 8u;
    for (uint8_t i = 0u; i < frame->len; i++) {
        frame->data[i] = (uint8_t)(seed + i);
    }
}

static void classic_can_log_frame(char direction, const char *tag,
                                  const nora_canfd_frame_t *frame,
                                  nora_canfd_status_t result)
{
    const uint8_t shown = (frame->len < CLASSIC_CAN_LOG_BYTES)
                        ? frame->len : CLASSIC_CAN_LOG_BYTES;

    if (frame->extended) {
        printf(" %c[CAN1 %s] id=0x%08lX len=%u data=", direction, tag,
               (unsigned long)frame->id, (unsigned)frame->len);
    } else {
        printf(" %c[CAN1 %s] id=0x%03lX len=%u data=", direction, tag,
               (unsigned long)frame->id, (unsigned)frame->len);
    }
    for (uint8_t i = 0u; i < shown; i++) {
        printf("%s%02X", (i == 0u) ? "" : " ", (unsigned)frame->data[i]);
    }
    if (frame->len > shown) {
        printf(" ... (%u bytes omitted)", (unsigned)(frame->len - shown));
    }
    if (result != NORA_CANFD_OK) {
        printf(" result=failed status=%d", (int)result);
    }
    printf("\n");
}

static bool classic_can_loopback_selftest(void)
{
    nora_canfd_frame_t tx;
    nora_canfd_frame_t rx;

    s_last_error = classic_can_controller_init(NORA_CANFD_MODE_INTERNAL_LOOPBACK);
    if (s_last_error != NORA_CANFD_OK) {
        return false;
    }

    classic_can_build_frame(0xA0u, &tx);
    memset(&rx, 0, sizeof(rx));
    s_last_error = nora_canfd_transmit(NORA_CANFD_INST_1, &tx);
    if (s_last_error != NORA_CANFD_OK) {
        return false;
    }
    s_last_error = nora_canfd_receive(NORA_CANFD_INST_1, &rx);
    if (s_last_error != NORA_CANFD_OK) {
        return false;
    }

    if ((rx.id != tx.id) || (rx.extended != tx.extended) ||
        (rx.fd != tx.fd) || (rx.brs != tx.brs) ||
        (rx.len != tx.len) || (memcmp(rx.data, tx.data, tx.len) != 0)) {
        s_last_error = NORA_CANFD_ERR_SEQUENCE;
        return false;
    }
    return true;
}

static const char *classic_can_bus_state_name(const nora_canfd_bus_status_t *status)
{
    if (status->bus_off) return "bus-off";
    if (status->error_passive) return "error-passive";
    if (status->error_warning) return "warning";
    return "active";
}

void classic_can_init_off(void)
{
    s_enabled = false;
    classic_can_restore_defaults(true);
    s_tx_count = 0u;
    s_rx_count = 0u;
    s_last_error = NORA_CANFD_OK;

    /* Normal boot state: transceiver in standby and CAN1 behind its PMD gate.
     * CLKGEN10 is intentionally not started until *cc0101 or *cc0102. */
    s_boot_off_ok = classic_can_set_standby(true);
    if (nora_canfd_module_enable(NORA_CANFD_INST_1, false) != NORA_CANFD_OK) {
        s_boot_off_ok = false;
    }
    if (!s_boot_off_ok) {
        printf(" CAN1: failed to establish boot-off state\n");
    }
}

bool classic_can_is_supported(void)
{
    return true;
}

bool classic_can_enable(bool periodic_tx_enabled)
{
    nora_clock_status_t clock_status = NORA_CLOCK_OK;

    /* *cc0101/02 are also the documented restore-defaults operations. */
    classic_can_restore_defaults(periodic_tx_enabled);
    if (s_enabled) {
        s_last_tx_ms = GetTicks();
        printf(" CAN1 already enabled: TX/RX id=0x123, periodic TX=%s\n",
               s_periodic_tx_enabled ? "on" : "off");
        return true;
    }

    /* Hold the physical bus disconnected until clock, PPS and the internal
     * loopback test have all succeeded. */
    if (!classic_can_set_standby(true) ||
        !sonora_clock_can_prepare(&clock_status)) {
        s_last_error = NORA_CANFD_ERR_UNSUPPORTED;
        printf(" CAN1: clock/standby setup failed (clock=%d)\n", (int)clock_status);
        classic_can_fail_safe_off();
        return false;
    }
    s_last_error = nora_canfd_module_enable(NORA_CANFD_INST_1, true);
    if (s_last_error != NORA_CANFD_OK ||
        !nora_pinmux_route_output(NORA_PPS_OUTPUT_CAN1TX, CLASSIC_CAN_TX_RP, true) ||
        !nora_pinmux_route_input(NORA_PPS_INPUT_CAN1RX, CLASSIC_CAN_RX_RP)) {
        printf(" CAN1: module/PPS setup failed (status=%d)\n", (int)s_last_error);
        classic_can_fail_safe_off();
        return false;
    }

    if (!classic_can_loopback_selftest()) {
        printf(" CAN1: internal loopback self-test failed (status=%d)\n", (int)s_last_error);
        classic_can_fail_safe_off();
        return false;
    }

    s_last_error = classic_can_controller_init(NORA_CANFD_MODE_NORMAL_CLASSIC);
    if (s_last_error != NORA_CANFD_OK || !classic_can_set_standby(false)) {
        printf(" CAN1: normal-mode setup failed (status=%d)\n", (int)s_last_error);
        classic_can_fail_safe_off();
        return false;
    }

    s_enabled = true;
    s_last_tx_ms = GetTicks();
    s_tx_count = 0u;
    s_rx_count = 0u;
    printf(" CAN1 Classic enabled: 500k, FD/BRS off, TX/RX id=0x123, periodic TX=%s, internal loopback PASS, J21 bus active\n",
           s_periodic_tx_enabled ? "on" : "off");
    return true;
}

bool classic_can_disable(void)
{
    bool ok = classic_can_set_standby(true);

    if (nora_canfd_deinit(NORA_CANFD_INST_1) != NORA_CANFD_OK) {
        ok = false;
    }
    if (nora_canfd_module_enable(NORA_CANFD_INST_1, false) != NORA_CANFD_OK) {
        ok = false;
    }
    s_enabled = false;
    if (ok) {
        printf(" CAN1 disabled: transceiver standby, module off\n");
    } else {
        printf(" CAN1 disable incomplete; transceiver standby was requested\n");
    }
    return ok;
}

bool classic_can_is_enabled(void)
{
    return s_enabled;
}

void classic_can_set_periodic_tx_enabled(bool enabled)
{
    if (enabled && !s_periodic_tx_enabled) {
        s_last_tx_ms = GetTicks();
    }
    s_periodic_tx_enabled = enabled;
}

bool classic_can_periodic_tx_enabled(void)
{
    return s_periodic_tx_enabled;
}

bool classic_can_set_tx_id(uint16_t id)
{
    if (id > CLASSIC_CAN_MAX_STD_ID) {
        return false;
    }
    s_tx_id = id;
    return true;
}

uint16_t classic_can_tx_id(void)
{
    return s_tx_id;
}

bool classic_can_set_rx_id(uint16_t id)
{
    if (id > CLASSIC_CAN_MAX_STD_ID) {
        return false;
    }
    s_rx_id = id;
    return true;
}

uint16_t classic_can_rx_id(void)
{
    return s_rx_id;
}

void classic_can_print_status(void)
{
    nora_canfd_bus_status_t status;

    if (!s_enabled) {
        printf(" CAN1 OFF (boot-off=%s, tx-periodic=%s, tx-id=0x%03X, rx-id=0x%03X; use *cc0101/02 to enable/reset)\n",
               s_boot_off_ok ? "ok" : "failed",
               s_periodic_tx_enabled ? "on" : "off",
               (unsigned)s_tx_id, (unsigned)s_rx_id);
        return;
    }

    s_last_error = nora_canfd_get_status(NORA_CANFD_INST_1, &status);
    if (s_last_error != NORA_CANFD_OK) {
        printf(" CAN1 Classic 500k ON (FD/BRS off), status read failed=%d tx-periodic=%s tx-id=0x%03X rx-id=0x%03X tx=%lu rx=%lu\n",
               (int)s_last_error, s_periodic_tx_enabled ? "on" : "off",
               (unsigned)s_tx_id, (unsigned)s_rx_id,
               (unsigned long)s_tx_count, (unsigned long)s_rx_count);
        return;
    }

    printf(" CAN1 Classic 500k ON (FD/BRS off) state=%s TEC=%u REC=%u tx-periodic=%s tx-id=0x%03X rx-id=0x%03X tx=%lu rx=%lu\n",
           classic_can_bus_state_name(&status),
           (unsigned)status.tx_err_count, (unsigned)status.rx_err_count,
           s_periodic_tx_enabled ? "on" : "off",
           (unsigned)s_tx_id, (unsigned)s_rx_id,
           (unsigned long)s_tx_count, (unsigned long)s_rx_count);
}

void classic_can_service(void)
{
    nora_canfd_frame_t frame;
    uint32_t now;
    unsigned drained = 0u;

    if (!s_enabled) {
        return;
    }

    while ((drained < 4u) && nora_canfd_rx_available(NORA_CANFD_INST_1)) {
        memset(&frame, 0, sizeof(frame));
        s_last_error = nora_canfd_receive(NORA_CANFD_INST_1, &frame);
        if (s_last_error != NORA_CANFD_OK) {
            printf(" [CAN1 Rx] failed=%d\n", (int)s_last_error);
            break;
        }
        drained++;
        /* The HAL's hardware filter is accept-all. Keep draining every frame,
         * but expose/count only the configured standard receive ID. */
        if (frame.extended || (frame.id != s_rx_id)) {
            continue;
        }
        s_rx_count++;
        classic_can_log_frame('>', "Rx", &frame, NORA_CANFD_OK);
    }

    if (!s_periodic_tx_enabled) {
        return;
    }

    now = GetTicks();
    if ((uint32_t)(now - s_last_tx_ms) < CLASSIC_CAN_PERIOD_MS) {
        return;
    }
    s_last_tx_ms = now;
    classic_can_build_frame((uint8_t)s_tx_count, &frame);
    s_last_error = nora_canfd_transmit(NORA_CANFD_INST_1, &frame);
    if (s_last_error == NORA_CANFD_OK) {
        s_tx_count++;
    }
    classic_can_log_frame('<', "Tx", &frame, s_last_error);
    classic_can_print_status();
}

#else

/* Keep project-wide source manifests simple while making the feature explicitly
 * unavailable outside AK512 Classic. */
void classic_can_init_off(void) { }
bool classic_can_is_supported(void) { return false; }
bool classic_can_enable(bool periodic_tx_enabled) { (void)periodic_tx_enabled; return false; }
bool classic_can_disable(void) { return true; }
bool classic_can_is_enabled(void) { return false; }
void classic_can_set_periodic_tx_enabled(bool enabled) { (void)enabled; }
bool classic_can_periodic_tx_enabled(void) { return false; }
bool classic_can_set_tx_id(uint16_t id) { (void)id; return false; }
uint16_t classic_can_tx_id(void) { return 0u; }
bool classic_can_set_rx_id(uint16_t id) { (void)id; return false; }
uint16_t classic_can_rx_id(void) { return 0u; }
void classic_can_print_status(void) { printf(" CAN1 unsupported in this build\n"); }
void classic_can_service(void) { }

#endif /* SONORA_APP_IS_CLASSIC && APP_TARGET == APP_TARGET_AK512 */
