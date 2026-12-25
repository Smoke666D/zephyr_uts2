/**
 *  @file       scpi_uart.c
 *  @brief      Обработчики SCPI-команд для интерфейсов UART / LIN (адаптивный на 1..4 канала)
 *  @details    Очереди и обмен TX/RX через шину работают с uint16_t (HWORD_DATA)
 *              для корректной поддержки 9-битного режима.
 */

/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/
#include "scpi_uart.h"
#include "system_bus_model.h"
#include "system_define.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/zbus/zbus.h>

#if (SCPI_UART_ENABLED == 1)

/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/
#define UART_MAX_CH_NUM     4
#define UART_SCPI_RX_DEPTH  256
#define UART_SCPI_ALIGN     4
#define UART_BAUD_MIN       1200
#define UART_BAUD_MAX       5000000L

enum {
#ifdef LIN1_NODE
    LIN_IDX_1,
#endif
#ifdef LIN2_NODE
    LIN_IDX_2,
#endif
#ifdef LIN3_NODE
    LIN_IDX_3,
#endif
#ifdef LIN4_NODE
    LIN_IDX_4,
#endif
    UART_CH_COUNT
};

/***************************************************************************************************
 *                                           PRIVATE DATA
 **************************************************************************************************/

static const int8_t uart_ch_to_idx[UART_MAX_CH_NUM] = {
#ifdef LIN1_NODE
    LIN_IDX_1,
#else
    -1,
#endif
#ifdef LIN2_NODE
    LIN_IDX_2,
#else
    -1,
#endif
#ifdef LIN3_NODE
    LIN_IDX_3,
#else
    -1,
#endif
#ifdef LIN4_NODE
    LIN_IDX_4,
#else
    -1,
#endif
};

static const SYSTEM_BUS_ID uart_baud_ch[UART_CH_COUNT] = {
#ifdef LIN1_NODE
    [LIN_IDX_1] = LIN1_BAUD,
#endif
#ifdef LIN2_NODE
    [LIN_IDX_2] = LIN2_BAUD,
#endif
#ifdef LIN3_NODE
    [LIN_IDX_3] = LIN3_BAUD,
#endif
#ifdef LIN4_NODE
    [LIN_IDX_4] = LIN4_BAUD,
#endif
};

static const SYSTEM_BUS_ID uart_parity_ch[UART_CH_COUNT] = {
#ifdef LIN1_NODE
    [LIN_IDX_1] = LIN1_PARITY,
#endif
#ifdef LIN2_NODE
    [LIN_IDX_2] = LIN2_PARITY,
#endif
#ifdef LIN3_NODE
    [LIN_IDX_3] = LIN3_PARITY,
#endif
#ifdef LIN4_NODE
    [LIN_IDX_4] = LIN4_PARITY,
#endif
};

static const SYSTEM_BUS_ID uart_stop_ch[UART_CH_COUNT] = {
#ifdef LIN1_NODE
    [LIN_IDX_1] = LIN1_STOP,
#endif
#ifdef LIN2_NODE
    [LIN_IDX_2] = LIN2_STOP,
#endif
#ifdef LIN3_NODE
    [LIN_IDX_3] = LIN3_STOP,
#endif
#ifdef LIN4_NODE
    [LIN_IDX_4] = LIN4_STOP,
#endif
};

static const SYSTEM_BUS_ID uart_bits_ch[UART_CH_COUNT] = {
#ifdef LIN1_NODE
    [LIN_IDX_1] = LIN1_DATA_BITS,
#endif
#ifdef LIN2_NODE
    [LIN_IDX_2] = LIN2_DATA_BITS,
#endif
#ifdef LIN3_NODE
    [LIN_IDX_3] = LIN3_DATA_BITS,
#endif
#ifdef LIN4_NODE
    [LIN_IDX_4] = LIN4_DATA_BITS,
#endif
};

static const SYSTEM_BUS_ID uart_tx_ch[UART_CH_COUNT] = {
#ifdef LIN1_NODE
    [LIN_IDX_1] = LIN1_TX,
#endif
#ifdef LIN2_NODE
    [LIN_IDX_2] = LIN2_TX,
#endif
#ifdef LIN3_NODE
    [LIN_IDX_3] = LIN3_TX,
#endif
#ifdef LIN4_NODE
    [LIN_IDX_4] = LIN4_TX,
#endif
};

/* Очереди приема RX для SCPI (uint16_t — поддержка до 9 бит) */
#ifdef LIN1_NODE
K_MSGQ_DEFINE(scpi_uart1_rx_msgq, sizeof(uint16_t), UART_SCPI_RX_DEPTH, UART_SCPI_ALIGN);
static void _lin1_rx_cb(const struct zbus_channel *const chan) {
    ARG_UNUSED(chan);
    uint16_t w = 0; SYSTEM_BUS_GET_P(LIN1_RX, &w); k_msgq_put(&scpi_uart1_rx_msgq, &w, K_NO_WAIT);
}
ZBUS_LISTENER_DEFINE(scpi_lin1_rx_listener, _lin1_rx_cb);
#endif

#ifdef LIN2_NODE
K_MSGQ_DEFINE(scpi_uart2_rx_msgq, sizeof(uint16_t), UART_SCPI_RX_DEPTH, UART_SCPI_ALIGN);
static void _lin2_rx_cb(const struct zbus_channel *const chan) {
    ARG_UNUSED(chan);
    uint16_t w = 0; SYSTEM_BUS_GET_P(LIN2_RX, &w); k_msgq_put(&scpi_uart2_rx_msgq, &w, K_NO_WAIT);
}
ZBUS_LISTENER_DEFINE(scpi_lin2_rx_listener, _lin2_rx_cb);
#endif

#ifdef LIN3_NODE
K_MSGQ_DEFINE(scpi_uart3_rx_msgq, sizeof(uint16_t), UART_SCPI_RX_DEPTH, UART_SCPI_ALIGN);
static void _lin3_rx_cb(const struct zbus_channel *const chan) {
    ARG_UNUSED(chan);
    uint16_t w = 0; SYSTEM_BUS_GET_P(LIN3_RX, &w); k_msgq_put(&scpi_uart3_rx_msgq, &w, K_NO_WAIT);
}
ZBUS_LISTENER_DEFINE(scpi_lin3_rx_listener, _lin3_rx_cb);
#endif

#ifdef LIN4_NODE
K_MSGQ_DEFINE(scpi_uart4_rx_msgq, sizeof(uint16_t), UART_SCPI_RX_DEPTH, UART_SCPI_ALIGN);
static void _lin4_rx_cb(const struct zbus_channel *const chan) {
    ARG_UNUSED(chan);
    uint16_t w = 0; SYSTEM_BUS_GET_P(LIN4_RX, &w); k_msgq_put(&scpi_uart4_rx_msgq, &w, K_NO_WAIT);
}
ZBUS_LISTENER_DEFINE(scpi_lin4_rx_listener, _lin4_rx_cb);
#endif

static struct k_msgq *const uart_rx_queues[UART_CH_COUNT] = {
#ifdef LIN1_NODE
    [LIN_IDX_1] = &scpi_uart1_rx_msgq,
#endif
#ifdef LIN2_NODE
    [LIN_IDX_2] = &scpi_uart2_rx_msgq,
#endif
#ifdef LIN3_NODE
    [LIN_IDX_3] = &scpi_uart3_rx_msgq,
#endif
#ifdef LIN4_NODE
    [LIN_IDX_4] = &scpi_uart4_rx_msgq,
#endif
};

static const scpi_choice_def_t parity_choices[] = {
    {"NONE", 0},
    {"ODD",  1},
    {"EVEN", 2},
    SCPI_CHOICE_LIST_END
};

/***************************************************************************************************
 *                                        PRIVATE FUNCTIONS
 **************************************************************************************************/

static bool _uart_ch_idx_get(scpi_t *const ctx, uint8_t *const out_idx)
{
    int32_t ch;
    if (!SCPI_ParamInt32(ctx, &ch, TRUE)) {
        return false;
    }
    if (ch < 1 || ch > UART_MAX_CH_NUM) {
        SCPI_ErrorPush(ctx, SCPI_ERROR_DATA_OUT_OF_RANGE); // -222
        return false;
    }
    if (uart_ch_to_idx[ch - 1] < 0) {
        SCPI_ErrorPush(ctx, SCPI_ERROR_HARDWARE_ERROR);   // -240 (канал выключен в DTS)
        return false;
    }
    *out_idx = (uint8_t)uart_ch_to_idx[ch - 1];
    return true;
}

static size_t _parse_space_hex_u16(const char *str, size_t len, uint16_t *out, size_t max_words, uint32_t max_val)
{
    size_t count = 0;
    const char *p = str;
    const char *end = str + len;

    while (p < end && count < max_words) {
        while (p < end && (*p == ' ' || *p == '\t')) p++;
        if (p >= end) break;

        char *next;
        unsigned long val = strtoul(p, &next, 16);
        if (next == p || val > max_val) return 0;

        out[count++] = (uint16_t)val;
        p = next;
    }
    return count;
}

static int _scpi_uart_init(void)
{
#ifdef LIN1_NODE
    bus_listener_attach(&scpi_lin1_rx_listener, LIN1_RX);
#endif
#ifdef LIN2_NODE
    bus_listener_attach(&scpi_lin2_rx_listener, LIN2_RX);
#endif
#ifdef LIN3_NODE
    bus_listener_attach(&scpi_lin3_rx_listener, LIN3_RX);
#endif
#ifdef LIN4_NODE
    bus_listener_attach(&scpi_lin4_rx_listener, LIN4_RX);
#endif
    return 0;
}
SYS_INIT(_scpi_uart_init, APPLICATION, 85);

/***************************************************************************************************
 *                                        SCPI CALLBACKS
 **************************************************************************************************/

/* UART:BAUDrate <1..4>, <baud> */
scpi_result_t cmd_uart_baud(scpi_t *context)
{
    uint8_t idx;
    int32_t baud;

    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;
    if (!SCPI_ParamInt32(context, &baud, TRUE)) return SCPI_RES_ERR;

    if (baud < UART_BAUD_MIN || baud > UART_BAUD_MAX) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    SERVER_CH_SET(uart_baud_ch[idx], (uint32_t)baud);
    return SCPI_RES_OK;
}

scpi_result_t cmd_uart_baud_q(scpi_t *context)
{
    uint8_t idx;
    uint32_t baud = 0;

    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;
    SERVER_CH_GET(uart_baud_ch[idx], &baud);
    SCPI_ResultUInt32(context, baud);
    return SCPI_RES_OK;
}

/* UART:PARity <1..4>, <NONE|ODD|EVEN> */
scpi_result_t cmd_uart_parity(scpi_t *context)
{
    uint8_t idx;
    int32_t parity;
    uint32_t bits = 8;

    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;
    if (!SCPI_ParamChoice(context, parity_choices, &parity, TRUE)) return SCPI_RES_ERR;

    SERVER_CH_GET(uart_bits_ch[idx], &bits);
    if (bits == 9U && parity != 0) {
        SCPI_ErrorPush(context, SCPI_ERROR_SETTINGS_CONFLICT); // -221: 9 бит несовместимо с parity на STM32
        return SCPI_RES_ERR;
    }

    SERVER_CH_SET(uart_parity_ch[idx], (uint32_t)parity);
    return SCPI_RES_OK;
}

scpi_result_t cmd_uart_parity_q(scpi_t *context)
{
    uint8_t idx;
    uint32_t parity = 0;

    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;
    SERVER_CH_GET(uart_parity_ch[idx], &parity);

    switch (parity) {
        case 1:  SCPI_ResultMnemonic(context, "ODD");  break;
        case 2:  SCPI_ResultMnemonic(context, "EVEN"); break;
        default: SCPI_ResultMnemonic(context, "NONE"); break;
    }
    return SCPI_RES_OK;
}

/* UART:STOPbits <1..4>, <1|2> */
scpi_result_t cmd_uart_stopbits(scpi_t *context)
{
    uint8_t idx;
    int32_t stop;

    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;
    if (!SCPI_ParamInt32(context, &stop, TRUE)) return SCPI_RES_ERR;

    if (stop != 1 && stop != 2) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    SERVER_CH_SET(uart_stop_ch[idx], (uint32_t)stop);
    return SCPI_RES_OK;
}

scpi_result_t cmd_uart_stopbits_q(scpi_t *context)
{
    uint8_t idx;
    uint32_t stop = 1;

    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;
    SERVER_CH_GET(uart_stop_ch[idx], &stop);
    SCPI_ResultUInt32(context, stop);
    return SCPI_RES_OK;
}

/* UART:BITS <1..4>, <7|8|9> */
scpi_result_t cmd_uart_databits(scpi_t *context)
{
    uint8_t idx;
    int32_t bits;
    uint32_t parity = 0;

    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;
    if (!SCPI_ParamInt32(context, &bits, TRUE)) return SCPI_RES_ERR;

    if (bits != 7 && bits != 8 && bits != 9) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    if (bits == 9) {
        #if !defined(CONFIG_UART_WIDE_DATA)
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_ERROR);
        return SCPI_RES_ERR;
        #endif
        SERVER_CH_GET(uart_parity_ch[idx], &parity);
        if (parity != 0U) {
            SCPI_ErrorPush(context, SCPI_ERROR_SETTINGS_CONFLICT); // -221
            return SCPI_RES_ERR;
        }
    }

    SERVER_CH_SET(uart_bits_ch[idx], (uint32_t)bits);
    return SCPI_RES_OK;
}

scpi_result_t cmd_uart_databits_q(scpi_t *context)
{
    uint8_t idx;
    uint32_t bits = 8;

    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;
    SERVER_CH_GET(uart_bits_ch[idx], &bits);
    SCPI_ResultUInt32(context, bits);
    return SCPI_RES_OK;
}

/* UART:TRANsmit <1..4>, "<text>" */
scpi_result_t cmd_uart_transmit(scpi_t *context)
{
    uint8_t idx;
    const char *str;
    size_t len;

    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;
    if (!SCPI_ParamCharacters(context, &str, &len, TRUE)) return SCPI_RES_ERR;

    for (size_t i = 0; i < len; i++) {
        uint16_t word = (uint16_t)(uint8_t)str[i];
        SYSTEM_BUS_SET_P(uart_tx_ch[idx], &word);
    }
    return SCPI_RES_OK;
}

/* UART:TRANsmit:HEX <1..4>, "<hex words>" (до 0x1FF в 9-битном режиме, до 0xFF в 8-битном) */
scpi_result_t cmd_uart_transmit_hex(scpi_t *context)
{
    uint8_t idx;
    const char *hex_str;
    size_t str_len;
    uint32_t bits = 8;
    uint16_t buf[128];

    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;
    if (!SCPI_ParamCharacters(context, &hex_str, &str_len, TRUE)) return SCPI_RES_ERR;

    SERVER_CH_GET(uart_bits_ch[idx], &bits);
    uint32_t max_val = (bits == 9U) ? 0x01FFU : ((bits == 7U) ? 0x007FU : 0x00FFU);

    char local_str[512];
    if (str_len >= sizeof(local_str)) str_len = sizeof(local_str) - 1;
    memcpy(local_str, hex_str, str_len);
    local_str[str_len] = '\0';

    size_t count = _parse_space_hex_u16(local_str, str_len, buf, ARRAY_SIZE(buf), max_val);
    if (str_len > 0 && count == 0) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    for (size_t i = 0; i < count; i++) {
        SYSTEM_BUS_SET_P(uart_tx_ch[idx], &buf[i]);
    }
    return SCPI_RES_OK;
}

/* UART:RECEive? <1..4> */
scpi_result_t cmd_uart_receive_q(scpi_t *context)
{
    uint8_t idx;
    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;

    char buf[256];
    size_t count = 0;
    uint16_t w;

    while (count < sizeof(buf) && k_msgq_get(uart_rx_queues[idx], &w, K_NO_WAIT) == 0) {
        buf[count++] = (char)(w & 0x00FFU);
    }

    if (count > 0) {
        SCPI_ResultCharacters(context, buf, count);
    } else {
        SCPI_ResultCharacters(context, "", 0);
    }
    return SCPI_RES_OK;
}

/* UART:RECEive:HEX? <1..4> (в 9-битном режиме печатает %03X) */
scpi_result_t cmd_uart_receive_hex_q(scpi_t *context)
{
    uint8_t idx;
    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;

    uint32_t bits = 8;
    SERVER_CH_GET(uart_bits_ch[idx], &bits);

    char resp[512];
    int offset = 0;
    uint16_t w;
    bool has_data = false;

    while (k_msgq_get(uart_rx_queues[idx], &w, K_NO_WAIT) == 0) {
        if (bits == 9U || w > 0x00FFU) {
            offset += snprintf(resp + offset, sizeof(resp) - offset,
                               has_data ? " %03X" : "%03X", (unsigned int)w);
        } else {
            offset += snprintf(resp + offset, sizeof(resp) - offset,
                               has_data ? " %02X" : "%02X", (unsigned int)w);
        }
        has_data = true;
        if (offset >= (int)sizeof(resp) - 6) break;
    }

    if (has_data) {
        SCPI_ResultCharacters(context, resp, offset);
    } else {
        SCPI_ResultCharacters(context, "NONE", 4);
    }
    return SCPI_RES_OK;
}

/* UART:COUNt? <1..4> */
scpi_result_t cmd_uart_count_q(scpi_t *context)
{
    uint8_t idx;
    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;

    uint32_t count = k_msgq_num_used_get(uart_rx_queues[idx]);
    SCPI_ResultUInt32(context, count);
    return SCPI_RES_OK;
}

/* UART:CLEar <1..4> */
scpi_result_t cmd_uart_clear(scpi_t *context)
{
    uint8_t idx;
    if (!_uart_ch_idx_get(context, &idx)) return SCPI_RES_ERR;

    k_msgq_purge(uart_rx_queues[idx]);
    return SCPI_RES_OK;
}

#endif /* SCPI_UART_ENABLED == 1 */