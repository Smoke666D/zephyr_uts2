/**
 *  @file       dev_lin.c
 *  @brief      Универсальный драйвер интерфейса UART / LIN (адаптивный на 1..4 канала)
 *  @details    Очереди TX/RX и каналы Zbus работают с типом uint16_t (HWORD_DATA)
 *              для нативной поддержки режимов 7, 8 и 9 бит данных.
 */

/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/
#include <stdbool.h>
#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/logging/log.h>
#include <zephyr/zbus/zbus.h>
#include <zephyr/sys/util.h>

#include "app_worker.h"
#include "system_bus_model.h"
#include "system_define.h"

LOG_MODULE_REGISTER(lin_driver, LOG_LEVEL_INF);

/***************************************************************************************************
 *                              АВТОДЕТЕКТ КАНАЛОВ В DEVICETREE
 **************************************************************************************************/

#if DT_NODE_HAS_STATUS(DT_ALIAS(lin_1), okay)
    #define LIN1_NODE DT_ALIAS(lin_1)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(uart8), okay)
    #define LIN1_NODE DT_NODELABEL(uart8)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(uart5), okay)
    #define LIN1_NODE DT_NODELABEL(uart5)
#endif

#if DT_NODE_HAS_STATUS(DT_ALIAS(lin_2), okay)
    #define LIN2_NODE DT_ALIAS(lin_2)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(uart9), okay)
    #define LIN2_NODE DT_NODELABEL(uart9)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(usart6), okay)
    #define LIN2_NODE DT_NODELABEL(usart6)
#endif

#if DT_NODE_HAS_STATUS(DT_ALIAS(lin_3), okay)
    #define LIN3_NODE DT_ALIAS(lin_3)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(uart7), okay)
    #define LIN3_NODE DT_NODELABEL(uart7)
#endif

#if DT_NODE_HAS_STATUS(DT_ALIAS(lin_4), okay)
    #define LIN4_NODE DT_ALIAS(lin_4)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(uart5), okay) && !defined(LIN1_NODE)
    #define LIN4_NODE DT_NODELABEL(uart5)
#endif

#if defined(LIN1_NODE) || defined(LIN2_NODE) || defined(LIN3_NODE) || defined(LIN4_NODE)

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
    NUM_UART_CHANNELS
};

/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/
#define LIN_MSGQ_LEN     32
#define LIN_MSGQ_ALIGN   4

#if defined(CONFIG_SOC_SERIES_STM32H7X)
    #define LIN_MEM_SEC __attribute__((section("DTCM")))
#else
    #define LIN_MEM_SEC
#endif

/***************************************************************************************************
 *                                          PRIVATE TYPES
 **************************************************************************************************/
typedef struct {
    uint32_t value[NUM_UART_CHANNELS];
} lin_param_msg_t;

typedef struct uart_channel_context
{
    const struct device        *dev;
    struct k_msgq              *tx_msgq;
    struct k_msgq              *rx_msgq;
    const struct zbus_channel  *rx_chan;
    SYSTEM_BUS_ID               baud_ch_id;
    SYSTEM_BUS_ID               parity_ch_id;
    SYSTEM_BUS_ID               stop_ch_id;
    SYSTEM_BUS_ID               bits_ch_id;
    uint32_t                    baudrate;
    uint32_t                    parity;    // 0: None, 1: Odd, 2: Even
    uint32_t                    stop_bits; // 1: 1 stop bit, 2: 2 stop bits
    uint32_t                    data_bits; // 7, 8, 9
} uart_channel_context_t;

/***************************************************************************************************
 *                                   PRIVATE FUNCTION PROTOTYPES
 **************************************************************************************************/
static void _lin_tx_handler(struct k_work *_work);
static void _uart_isr_callback(const struct device *_dev, void *_user_data);
static void _uart_rx_handler(struct k_work *_work);
static int  _apply_uart_config(uart_channel_context_t *ctx);
static int  _uart_subsystem_init(void);

static void _lin_baud_listener_cb(const struct zbus_channel *const _p_chan);
static void _lin_parity_listener_cb(const struct zbus_channel *const _p_chan);
static void _lin_stop_listener_cb(const struct zbus_channel *const _p_chan);
static void _lin_bits_listener_cb(const struct zbus_channel *const _p_chan);

/***************************************************************************************************
 *                       УСЛОВНОЕ ВЫДЕЛЕНИЕ ОЧЕРЕДЕЙ И КАНАЛОВ (uint16_t)
 **************************************************************************************************/

#ifdef LIN1_NODE
K_MSGQ_DEFINE(lin1_deamon_tx_msgq, sizeof(uint16_t), LIN_MSGQ_LEN, LIN_MSGQ_ALIGN);
K_MSGQ_DEFINE(lin1_deamon_rx_msgq, sizeof(uint16_t), LIN_MSGQ_LEN, LIN_MSGQ_ALIGN);
ZBUS_CHAN_DEFINE(lin1_rx_chan, uint16_t, NULL, NULL, ZBUS_OBSERVERS_EMPTY, ZBUS_MSG_INIT(0));
#endif

#ifdef LIN2_NODE
K_MSGQ_DEFINE(lin2_deamon_tx_msgq, sizeof(uint16_t), LIN_MSGQ_LEN, LIN_MSGQ_ALIGN);
K_MSGQ_DEFINE(lin2_deamon_rx_msgq, sizeof(uint16_t), LIN_MSGQ_LEN, LIN_MSGQ_ALIGN);
ZBUS_CHAN_DEFINE(lin2_rx_chan, uint16_t, NULL, NULL, ZBUS_OBSERVERS_EMPTY, ZBUS_MSG_INIT(0));
#endif

#ifdef LIN3_NODE
K_MSGQ_DEFINE(lin3_deamon_tx_msgq, sizeof(uint16_t), LIN_MSGQ_LEN, LIN_MSGQ_ALIGN);
K_MSGQ_DEFINE(lin3_deamon_rx_msgq, sizeof(uint16_t), LIN_MSGQ_LEN, LIN_MSGQ_ALIGN);
ZBUS_CHAN_DEFINE(lin3_rx_chan, uint16_t, NULL, NULL, ZBUS_OBSERVERS_EMPTY, ZBUS_MSG_INIT(0));
#endif

#ifdef LIN4_NODE
K_MSGQ_DEFINE(lin4_deamon_tx_msgq, sizeof(uint16_t), LIN_MSGQ_LEN, LIN_MSGQ_ALIGN);
K_MSGQ_DEFINE(lin4_deamon_rx_msgq, sizeof(uint16_t), LIN_MSGQ_LEN, LIN_MSGQ_ALIGN);
ZBUS_CHAN_DEFINE(lin4_rx_chan, uint16_t, NULL, NULL, ZBUS_OBSERVERS_EMPTY, ZBUS_MSG_INIT(0));
#endif

static uart_channel_context_t uart_contexts[NUM_UART_CHANNELS] =
{
#ifdef LIN1_NODE
    [LIN_IDX_1] = {
        .dev          = DEVICE_DT_GET(LIN1_NODE),
        .tx_msgq      = &lin1_deamon_tx_msgq,
        .rx_msgq      = &lin1_deamon_rx_msgq,
        .rx_chan      = &lin1_rx_chan,
        .baud_ch_id   = LIN1_BAUD,
        .parity_ch_id = LIN1_PARITY,
        .stop_ch_id   = LIN1_STOP,
        .bits_ch_id   = LIN1_DATA_BITS,
        .baudrate     = DT_PROP_OR(LIN1_NODE, current_speed, 19200),
        .parity       = 0,
        .stop_bits    = 1,
        .data_bits    = 8,
    },
#endif
#ifdef LIN2_NODE
    [LIN_IDX_2] = {
        .dev          = DEVICE_DT_GET(LIN2_NODE),
        .tx_msgq      = &lin2_deamon_tx_msgq,
        .rx_msgq      = &lin2_deamon_rx_msgq,
        .rx_chan      = &lin2_rx_chan,
        .baud_ch_id   = LIN2_BAUD,
        .parity_ch_id = LIN2_PARITY,
        .stop_ch_id   = LIN2_STOP,
        .bits_ch_id   = LIN2_DATA_BITS,
        .baudrate     = DT_PROP_OR(LIN2_NODE, current_speed, 19200),
        .parity       = 0,
        .stop_bits    = 1,
        .data_bits    = 8,
    },
#endif
#ifdef LIN3_NODE
    [LIN_IDX_3] = {
        .dev          = DEVICE_DT_GET(LIN3_NODE),
        .tx_msgq      = &lin3_deamon_tx_msgq,
        .rx_msgq      = &lin3_deamon_rx_msgq,
        .rx_chan      = &lin3_rx_chan,
        .baud_ch_id   = LIN3_BAUD,
        .parity_ch_id = LIN3_PARITY,
        .stop_ch_id   = LIN3_STOP,
        .bits_ch_id   = LIN3_DATA_BITS,
        .baudrate     = DT_PROP_OR(LIN3_NODE, current_speed, 19200),
        .parity       = 0,
        .stop_bits    = 1,
        .data_bits    = 8,
    },
#endif
#ifdef LIN4_NODE
    [LIN_IDX_4] = {
        .dev          = DEVICE_DT_GET(LIN4_NODE),
        .tx_msgq      = &lin4_deamon_tx_msgq,
        .rx_msgq      = &lin4_deamon_rx_msgq,
        .rx_chan      = &lin4_rx_chan,
        .baud_ch_id   = LIN4_BAUD,
        .parity_ch_id = LIN4_PARITY,
        .stop_ch_id   = LIN4_STOP,
        .bits_ch_id   = LIN4_DATA_BITS,
        .baudrate     = DT_PROP_OR(LIN4_NODE, current_speed, 19200),
        .parity       = 0,
        .stop_bits    = 1,
        .data_bits    = 8,
    },
#endif
};

static struct k_work       uart_rx_task                          LIN_MEM_SEC;
static struct k_poll_event lin_tx_poll_events[NUM_UART_CHANNELS] LIN_MEM_SEC;
static struct k_work_poll  lin_tx_task                           LIN_MEM_SEC;

ZBUS_LISTENER_DEFINE(lin_baud_listener,   _lin_baud_listener_cb);
ZBUS_LISTENER_DEFINE(lin_parity_listener, _lin_parity_listener_cb);
ZBUS_LISTENER_DEFINE(lin_stop_listener,   _lin_stop_listener_cb);
ZBUS_LISTENER_DEFINE(lin_bits_listener,   _lin_bits_listener_cb);

ZBUS_CHAN_DEFINE(lin_baud_chan,   lin_param_msg_t, NULL, NULL, lin_baud_listener,   ZBUS_MSG_INIT(0));
ZBUS_CHAN_DEFINE(lin_parity_chan, lin_param_msg_t, NULL, NULL, lin_parity_listener, ZBUS_MSG_INIT(0));
ZBUS_CHAN_DEFINE(lin_stop_chan,   lin_param_msg_t, NULL, NULL, lin_stop_listener,   ZBUS_MSG_INIT(0));
ZBUS_CHAN_DEFINE(lin_bits_chan,   lin_param_msg_t, NULL, NULL, lin_bits_listener,   ZBUS_MSG_INIT(0));

/***************************************************************************************************
 *                                        PRIVATE FUNCTIONS
 **************************************************************************************************/

static int _apply_uart_config(uart_channel_context_t *ctx)
{
    enum uart_config_parity parity = UART_CFG_PARITY_NONE;
    switch (ctx->parity) {
        case 1:  parity = UART_CFG_PARITY_ODD;  break;
        case 2:  parity = UART_CFG_PARITY_EVEN; break;
        default: parity = UART_CFG_PARITY_NONE; break;
    }

    enum uart_config_stop_bits stop_bits = UART_CFG_STOP_BITS_1;
    switch (ctx->stop_bits) {
        case 2:  stop_bits = UART_CFG_STOP_BITS_2; break;
        default: stop_bits = UART_CFG_STOP_BITS_1; break;
    }

    enum uart_config_data_bits data_bits = UART_CFG_DATA_BITS_8;
    switch (ctx->data_bits) {
        case 7:  data_bits = UART_CFG_DATA_BITS_7; break;
        case 9:
            #if !defined(CONFIG_UART_WIDE_DATA)
            LOG_ERR("%s: enable CONFIG_UART_WIDE_DATA=y for 9-bit mode!", ctx->dev->name);
            return -ENOTSUP;
            #else
            if (parity != UART_CFG_PARITY_NONE) {
                LOG_ERR("%s: 9 data bits require parity=NONE on STM32!", ctx->dev->name);
                return -ENOTSUP;
            }
            data_bits = UART_CFG_DATA_BITS_9;
            break;
            #endif
        default: data_bits = UART_CFG_DATA_BITS_8; break;
    }

    struct uart_config uart_cfg = {
        .baudrate  = ctx->baudrate,
        .parity    = parity,
        .stop_bits = stop_bits,
        .data_bits = data_bits,
        .flow_ctrl = UART_CFG_FLOW_CTRL_NONE,
    };

    int ret = uart_configure(ctx->dev, &uart_cfg);
    if (ret != 0) {
        LOG_ERR("Failed to configure %s (err %d)", ctx->dev->name, ret);
    } else {
        LOG_INF("%s configured: %u baud, %u bits, parity=%u, stop=%u",
                ctx->dev->name, ctx->baudrate, ctx->data_bits, ctx->parity, ctx->stop_bits);
    }
    return ret;
}

static void _lin_baud_listener_cb(const struct zbus_channel *const _p_chan)
{
    const lin_param_msg_t *msg = (const lin_param_msg_t *)zbus_chan_const_msg(_p_chan);

    for (uint8_t i = 0; i < NUM_UART_CHANNELS; i++) {
        if (msg->value[i] != 0 && msg->value[i] != uart_contexts[i].baudrate) {
            uart_contexts[i].baudrate = msg->value[i];
            _apply_uart_config(&uart_contexts[i]);
        }
    }
}

static void _lin_parity_listener_cb(const struct zbus_channel *const _p_chan)
{
    const lin_param_msg_t *msg = (const lin_param_msg_t *)zbus_chan_const_msg(_p_chan);

    for (uint8_t i = 0; i < NUM_UART_CHANNELS; i++) {
        if (msg->value[i] != uart_contexts[i].parity) {
            uart_contexts[i].parity = msg->value[i];
            _apply_uart_config(&uart_contexts[i]);
        }
    }
}

static void _lin_stop_listener_cb(const struct zbus_channel *const _p_chan)
{
    const lin_param_msg_t *msg = (const lin_param_msg_t *)zbus_chan_const_msg(_p_chan);

    for (uint8_t i = 0; i < NUM_UART_CHANNELS; i++) {
        if (msg->value[i] != 0 && msg->value[i] != uart_contexts[i].stop_bits) {
            uart_contexts[i].stop_bits = msg->value[i];
            _apply_uart_config(&uart_contexts[i]);
        }
    }
}

static void _lin_bits_listener_cb(const struct zbus_channel *const _p_chan)
{
    const lin_param_msg_t *msg = (const lin_param_msg_t *)zbus_chan_const_msg(_p_chan);

    for (uint8_t i = 0; i < NUM_UART_CHANNELS; i++) {
        if (msg->value[i] != 0 && msg->value[i] != uart_contexts[i].data_bits) {
            uart_contexts[i].data_bits = msg->value[i];
            _apply_uart_config(&uart_contexts[i]);
        }
    }
}

static void _lin_tx_handler(struct k_work *_work)
{
    ARG_UNUSED(_work);

    for (int i = 0; i < NUM_UART_CHANNELS; i++) {
        if (lin_tx_poll_events[i].state == K_POLL_STATE_MSGQ_DATA_AVAILABLE) {
            lin_tx_poll_events[i].state = K_POLL_STATE_NOT_READY;
            uart_irq_tx_enable(uart_contexts[i].dev);
        }
    }

    app_worker_poll_submit(&lin_tx_task, lin_tx_poll_events, ARRAY_SIZE(lin_tx_poll_events), LIN_K_WORK);
}

static void _uart_isr_callback(const struct device *_dev, void *_user_data)
{
    uart_channel_context_t *ctx = (uart_channel_context_t *)_user_data;

    uart_irq_update(_dev);

    // TX: передача 16-битного слова из очереди
    if (uart_irq_tx_ready(_dev)) {
        uint16_t word = 0;

        if (k_msgq_get(ctx->tx_msgq, &word, K_NO_WAIT) == 0) {
            #if defined(CONFIG_UART_WIDE_DATA)
            if (ctx->data_bits == 9U) {
                word &= 0x01FFU;
                uart_fifo_fill_u16(_dev, &word, 1);
            } else
            #endif
            {
                uint8_t byte_to_send = (uint8_t)(word & 0x00FFU);
                uart_fifo_fill(_dev, &byte_to_send, 1);
            }
        } else {
            uart_irq_tx_disable(_dev);
        }
    }

    // RX: вычитываем аппаратный FIFO в очередь uint16_t
    if (uart_irq_rx_ready(_dev)) {
        bool has_data = false;

        #if defined(CONFIG_UART_WIDE_DATA)
        if (ctx->data_bits == 9U) {
            uint16_t word = 0;
            while (uart_fifo_read_u16(_dev, &word, 1) > 0) {
                word &= 0x01FFU;
                k_msgq_put(ctx->rx_msgq, &word, K_NO_WAIT);
                has_data = true;
            }
        } else
        #endif
        {
            uint8_t received_byte = 0;
            while (uart_fifo_read(_dev, &received_byte, 1) > 0) {
                uint16_t word = (uint16_t)received_byte;
                k_msgq_put(ctx->rx_msgq, &word, K_NO_WAIT);
                has_data = true;
            }
        }

        if (has_data) {
            app_worker_submit(&uart_rx_task, LIN_K_WORK);
        }
    }
}

static void _uart_rx_handler(struct k_work *_work)
{
    ARG_UNUSED(_work);
    uint16_t data;

    for (int i = 0; i < NUM_UART_CHANNELS; i++) {
        while (k_msgq_get(uart_contexts[i].rx_msgq, &data, K_NO_WAIT) == 0) {
            zbus_chan_pub(uart_contexts[i].rx_chan, &data, K_NO_WAIT);
        }
    }
}

static int _uart_subsystem_init(void)
{
    k_work_init(&uart_rx_task, _uart_rx_handler);

    for (int i = 0; i < NUM_UART_CHANNELS; i++) {
        uart_channel_context_t *ctx = &uart_contexts[i];

        if (!device_is_ready(ctx->dev)) {
            LOG_ERR("LIN device %s is not ready!", ctx->dev->name);
            continue;
        }

        _apply_uart_config(ctx);

        uart_irq_callback_user_data_set(ctx->dev, _uart_isr_callback, (void *)ctx);
        uart_irq_rx_enable(ctx->dev);

        k_poll_event_init(&lin_tx_poll_events[i],
                          K_POLL_TYPE_MSGQ_DATA_AVAILABLE,
                          K_POLL_MODE_NOTIFY_ONLY,
                          ctx->tx_msgq);

        SERVER_CH_SET_NO_NOTIFY(ctx->baud_ch_id,   ctx->baudrate);
        SERVER_CH_SET_NO_NOTIFY(ctx->parity_ch_id, ctx->parity);
        SERVER_CH_SET_NO_NOTIFY(ctx->stop_ch_id,   ctx->stop_bits);
        SERVER_CH_SET_NO_NOTIFY(ctx->bits_ch_id,   ctx->data_bits);
    }

    k_work_poll_init(&lin_tx_task, _lin_tx_handler);
    app_worker_poll_submit(&lin_tx_task, lin_tx_poll_events, ARRAY_SIZE(lin_tx_poll_events), LIN_K_WORK);

    return 0;
}

SYS_INIT(_uart_subsystem_init, LIN_DEAMON_INIT_LEVEL, LIN_DEAMON_INIT_PRIOR);

/***************************************************************************************************
 *                    КАНАЛЫ СИСТЕМНОЙ ШИНЫ (TX/RX — HWORD_DATA = uint16_t)
 **************************************************************************************************/

#ifdef LIN1_NODE
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(LIN1_TX, &lin1_deamon_tx_msgq, HWORD_DATA);
SERVER_CHANNEL_DEFINE(LIN1_RX,                &lin1_rx_chan,        0, HWORD_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN1_BAUD,      &lin_baud_chan,       LIN_IDX_1, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN1_PARITY,    &lin_parity_chan,     LIN_IDX_1, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN1_STOP,      &lin_stop_chan,       LIN_IDX_1, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN1_DATA_BITS, &lin_bits_chan,       LIN_IDX_1, UINT_DATA);
#endif

#ifdef LIN2_NODE
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(LIN2_TX, &lin2_deamon_tx_msgq, HWORD_DATA);
SERVER_CHANNEL_DEFINE(LIN2_RX,                &lin2_rx_chan,        0, HWORD_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN2_BAUD,      &lin_baud_chan,       LIN_IDX_2, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN2_PARITY,    &lin_parity_chan,     LIN_IDX_2, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN2_STOP,      &lin_stop_chan,       LIN_IDX_2, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN2_DATA_BITS, &lin_bits_chan,       LIN_IDX_2, UINT_DATA);
#endif

#ifdef LIN3_NODE
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(LIN3_TX, &lin3_deamon_tx_msgq, HWORD_DATA);
SERVER_CHANNEL_DEFINE(LIN3_RX,                &lin3_rx_chan,        0, HWORD_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN3_BAUD,      &lin_baud_chan,       LIN_IDX_3, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN3_PARITY,    &lin_parity_chan,     LIN_IDX_3, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN3_STOP,      &lin_stop_chan,       LIN_IDX_3, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN3_DATA_BITS, &lin_bits_chan,       LIN_IDX_3, UINT_DATA);
#endif

#ifdef LIN4_NODE
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(LIN4_TX, &lin4_deamon_tx_msgq, HWORD_DATA);
SERVER_CHANNEL_DEFINE(LIN4_RX,                &lin4_rx_chan,        0, HWORD_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN4_BAUD,      &lin_baud_chan,       LIN_IDX_4, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN4_PARITY,    &lin_parity_chan,     LIN_IDX_4, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN4_STOP,      &lin_stop_chan,       LIN_IDX_4, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(LIN4_DATA_BITS, &lin_bits_chan,       LIN_IDX_4, UINT_DATA);
#endif

#endif /* defined(LIN1_NODE) || ... */