/**
 *  @file       dev_can.c
 *  @brief      Универсальный адаптивный модуль Classic CAN / CAN FD (1..3 канала)
 *  @details    Автоматически компилирует только те каналы (1, 2 или 3), которые
 *              активированы в DeviceTree (status = "okay"). Поддерживает как fdcanX, так и canX.
 */

#include "app_worker.h"
#include "system_bus_model.h"
#include "system_define.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/drivers/can.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>
#include <zephyr/zbus/zbus.h>

LOG_MODULE_REGISTER(dev_can_init, LOG_LEVEL_INF);

/***************************************************************************************************
 *                              АВТОДЕТЕКТ КАНАЛОВ В DEVICETREE
 **************************************************************************************************/

/* Проверяем наличие и активность каждого из 3 каналов (fdcanX или canX) */
#if DT_NODE_HAS_STATUS(DT_NODELABEL(fdcan1), okay)
    #define CAN1_NODE DT_NODELABEL(fdcan1)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(can1), okay)
    #define CAN1_NODE DT_NODELABEL(can1)
#endif

#if DT_NODE_HAS_STATUS(DT_NODELABEL(fdcan2), okay)
    #define CAN2_NODE DT_NODELABEL(fdcan2)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(can2), okay)
    #define CAN2_NODE DT_NODELABEL(can2)
#endif

#if DT_NODE_HAS_STATUS(DT_NODELABEL(fdcan3), okay)
    #define CAN3_NODE DT_NODELABEL(fdcan3)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(can3), okay)
    #define CAN3_NODE DT_NODELABEL(can3)
#endif

/* Если не объявлен ни один канал, весь код ниже автоматически вырезается */
#if defined(CAN1_NODE) || defined(CAN2_NODE) || defined(CAN3_NODE)

/* Динамическое вычисление индексов и общего числа активных каналов (1..3) */
enum {
#ifdef CAN1_NODE
    CAN_IDX_1,
#endif
#ifdef CAN2_NODE
    CAN_IDX_2,
#endif
#ifdef CAN3_NODE
    CAN_IDX_3,
#endif
    NUM_CAN_CHANNELS
};

#define CAN_MSGQ_LEN     15
#define CAN_MSGQ_ALIGN   4
#define CAN_TX_TMO_MS    50

/* Секция DTCM доступна только на H7; на других МК размещаем в обычной RAM */
#if defined(CONFIG_SOC_SERIES_STM32H7X)
    #define CAN_MEM_SEC __attribute__((section("DTCM")))
#else
    #define CAN_MEM_SEC
#endif

#if defined(CONFIG_CAN_FD_MODE)
    #define CAN_DT_DATA_BAUD(node) DT_PROP_OR(node, bitrate_data, 0)
#else
    #define CAN_DT_DATA_BAUD(node) 0
#endif

/***************************************************************************************************
 *                                          PRIVATE TYPES
 **************************************************************************************************/

 typedef struct {
    float value[NUM_CAN_CHANNELS * 2]; 
} canfd_sp_t;

typedef struct {
    bool value[NUM_CAN_CHANNELS * 2];
} canfd_state_t;

typedef struct {
    uint32_t value[NUM_CAN_CHANNELS * 2];
} canfd_brate_t;

typedef struct {
    uint32_t value[NUM_CAN_CHANNELS];
} canfd_status_t;

typedef struct {
    const struct device               *p_can_dev;
    struct k_msgq                     *p_tx_msgq;
    struct k_msgq                     *p_rx_msgq;
    const struct zbus_channel         *p_rx_zbus_chan;
    struct can_state_change_callback   state_cb;
    float                              sample_point; 
    SYSTEM_BUS_ID                      sp_ch_id;
    SYSTEM_BUS_ID                      state_ch_id;
    SYSTEM_BUS_ID                      listen_ch_id;
    SYSTEM_BUS_ID                      status_ch_id;
    SYSTEM_BUS_ID                      baud_nom_id;
#if defined(CONFIG_CAN_FD_MODE)
    SYSTEM_BUS_ID                      baud_data_id;
    SYSTEM_BUS_ID                      sp_data_ch_id;
    float                              data_sample_point; 
#endif
    uint32_t                           nominal_baud;
    uint32_t                           data_baud;
    bool                               supports_fd;
    bool                               is_on;
    bool                               listen_only;
} can_tx_ctx_t;

/***************************************************************************************************
 *                                   PRIVATE FUNCTION PROTOTYPES
 **************************************************************************************************/
static void _can_state_listener_cb(const struct zbus_channel *const _p_chan);
static void _can_baud_listener_cb(const struct zbus_channel *const _p_chan);
static void _can_sp_listener_cb(const struct zbus_channel *const _p_chan);
static void _can_state_change_cb(const struct device *dev,
                                 struct can_state_change_callback *callback,
                                 enum can_state state,
                                 struct can_bus_err_cnt err_cnt);
static void _can_tx_done_cb(const struct device *const _p_dev, const int _err, void *const _p_user_data);
static void _can_tx_hdlr(struct k_work *const _p_work);
static void _can_rx_hdlr(struct k_work *const _p_work);
static void _can_rx_cb(const struct device *const _p_dev, struct can_frame *const _p_frame, void *const _p_user_data);
static int  _dev_can_init(void);

/***************************************************************************************************
 *                                 УСЛОВНОЕ ВЫДЕЛЕНИЕ ОЧЕРЕДЕЙ И КАНАЛОВ
 **************************************************************************************************/

#ifdef CAN1_NODE
K_MSGQ_DEFINE(can1_tx_msgq, sizeof(system_can_message_t), CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);
K_MSGQ_DEFINE(can1_rx_msgq, sizeof(struct can_frame),      CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);
ZBUS_CHAN_DEFINE(can1_rx_chan, system_can_message_t, NULL, NULL, ZBUS_OBSERVERS_EMPTY, ZBUS_MSG_INIT(0));
#endif

#ifdef CAN2_NODE
K_MSGQ_DEFINE(can2_tx_msgq, sizeof(system_can_message_t), CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);
K_MSGQ_DEFINE(can2_rx_msgq, sizeof(struct can_frame),      CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);
ZBUS_CHAN_DEFINE(can2_rx_chan, system_can_message_t, NULL, NULL, ZBUS_OBSERVERS_EMPTY, ZBUS_MSG_INIT(0));
#endif

#ifdef CAN3_NODE
K_MSGQ_DEFINE(can3_tx_msgq, sizeof(system_can_message_t), CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);
K_MSGQ_DEFINE(can3_rx_msgq, sizeof(struct can_frame),      CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);
ZBUS_CHAN_DEFINE(can3_rx_chan, system_can_message_t, NULL, NULL, ZBUS_OBSERVERS_EMPTY, ZBUS_MSG_INIT(0));
#endif

#define CAN_DT_SAMPLE_POINT(node) ((float)DT_PROP_OR(node, sample_point, 875) / 10.0f)
#if defined(CONFIG_CAN_FD_MODE)
    #define CAN_DT_DATA_SAMPLE_POINT(node) ((float)DT_PROP_OR(node, sample_point_data, 875) / 10.0f)
#endif

static can_tx_ctx_t can_contexts[NUM_CAN_CHANNELS] =
{
#ifdef CAN1_NODE
    [CAN_IDX_1] = {
        .p_can_dev      = DEVICE_DT_GET(CAN1_NODE),
        .p_tx_msgq      = &can1_tx_msgq,
        .p_rx_msgq      = &can1_rx_msgq,
        .p_rx_zbus_chan = &can1_rx_chan,
        .sp_ch_id     = CAN1_SP,
        .sample_point = CAN_DT_SAMPLE_POINT(CAN1_NODE),
        .state_ch_id    = CAN1_STATE,
        .listen_ch_id   = CAN1_LIST,
        .status_ch_id   = CAN1_STATUS,
        .baud_nom_id    = CAN1_BAUD_NOM,
#if defined(CONFIG_CAN_FD_MODE)
        .baud_data_id   = CAN1_BAUD_DATA,
        .sp_data_ch_id  = CAN1_SP_DATA,
        .data_sample_point = CAN_DT_DATA_SAMPLE_POINT(CAN1_NODE),
#endif
        .nominal_baud   = DT_PROP_OR(CAN1_NODE, bitrate, 500000),
        .data_baud      = CAN_DT_DATA_BAUD(CAN1_NODE),
    },
#endif
#ifdef CAN2_NODE
    [CAN_IDX_2] = {
        .p_can_dev      = DEVICE_DT_GET(CAN2_NODE),
        .p_tx_msgq      = &can2_tx_msgq,
        .p_rx_msgq      = &can2_rx_msgq,
        .p_rx_zbus_chan = &can2_rx_chan,
        .sp_ch_id       = CAN2_SP,
        .sample_point   = CAN_DT_SAMPLE_POINT(CAN2_NODE),
        .state_ch_id    = CAN2_STATE,
        .listen_ch_id   = CAN2_LIST,
        .status_ch_id   = CAN2_STATUS,
        .baud_nom_id    = CAN2_BAUD_NOM,
#if defined(CONFIG_CAN_FD_MODE)
        .baud_data_id   = CAN2_BAUD_DATA,
        .sp_data_ch_id  = CAN2_SP_DATA,
        .data_sample_point = CAN_DT_DATA_SAMPLE_POINT(CAN2_NODE),
#endif
        .nominal_baud   = DT_PROP_OR(CAN2_NODE, bitrate, 500000),
        .data_baud      = CAN_DT_DATA_BAUD(CAN2_NODE),
    },
#endif
#ifdef CAN3_NODE
    [CAN_IDX_3] = {
        .p_can_dev      = DEVICE_DT_GET(CAN3_NODE),
        .p_tx_msgq      = &can3_tx_msgq,
        .p_rx_msgq      = &can3_rx_msgq,
        .p_rx_zbus_chan = &can3_rx_chan,
        .sp_ch_id       = CAN3_SP,
        .sample_point   = CAN_DT_SAMPLE_POINT(CAN3_NODE),
        .state_ch_id    = CAN3_STATE,
        .listen_ch_id   = CAN3_LIST,
        .status_ch_id   = CAN3_STATUS,
        .baud_nom_id    = CAN3_BAUD_NOM,
#if defined(CONFIG_CAN_FD_MODE)
        .baud_data_id   = CAN3_BAUD_DATA,
        .sp_data_ch_id  = CAN3_SP_DATA,
        .data_sample_point = CAN_DT_DATA_SAMPLE_POINT(CAN3_NODE),
#endif
        .nominal_baud   = DT_PROP_OR(CAN3_NODE, bitrate, 500000),
        .data_baud      = CAN_DT_DATA_BAUD(CAN3_NODE),
    },
#endif
};

static struct k_work       can_rx_task                         CAN_MEM_SEC;
static struct k_poll_event can_tx_poll_events[NUM_CAN_CHANNELS] CAN_MEM_SEC;
static struct k_work_poll  can_task                            CAN_MEM_SEC;

ZBUS_LISTENER_DEFINE(can_state_listener, _can_state_listener_cb);
ZBUS_LISTENER_DEFINE(can_baud_listener,  _can_baud_listener_cb);
ZBUS_LISTENER_DEFINE(can_sp_listener, _can_sp_listener_cb);

ZBUS_CHAN_DEFINE(can_sp_chan, canfd_sp_t, NULL, NULL, can_sp_listener, ZBUS_MSG_INIT(0));
ZBUS_CHAN_DEFINE(can_status_chan, canfd_status_t, NULL, NULL, ZBUS_OBSERVERS_EMPTY, ZBUS_MSG_INIT(0));
ZBUS_CHAN_DEFINE(can_state_chan,  canfd_state_t,  NULL, NULL, can_state_listener,   ZBUS_MSG_INIT(0));
ZBUS_CHAN_DEFINE(can_brate_chan,  canfd_brate_t,  NULL, NULL, can_baud_listener,    ZBUS_MSG_INIT(0));

/***************************************************************************************************
 *                                        PRIVATE FUNCTIONS
 **************************************************************************************************/

static void _can_state_change_cb(const struct device *dev,
                                 struct can_state_change_callback *callback,
                                 enum can_state state,
                                 struct can_bus_err_cnt err_cnt)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(err_cnt);

    /* Получаем указатель на контекст канала прямо из указателя на callback */
    can_tx_ctx_t *p_ctx = CONTAINER_OF(callback, can_tx_ctx_t, state_cb);

    CAN_STATUS_t status = CAN_UNKNOWN;
    switch (state) 
    {
        case CAN_STATE_ERROR_ACTIVE:  status = CAN_ACTIVE;  break;
        case CAN_STATE_ERROR_WARNING: status = CAN_WARNING; break;
        case CAN_STATE_ERROR_PASSIVE: status = CAN_PASSIVE; break;
        case CAN_STATE_BUS_OFF:       status = CAN_BUS_OFF; break;                         
        case CAN_STATE_STOPPED:       status = CAN_STOPPED; break;
        default: break;
    }

    SERVER_CH_SET(p_ctx->status_ch_id, (uint32_t)status);
}

static inline uint16_t _sp_percent_to_permille(float _sp_percent)
{
    if (_sp_percent <= 0.0f) {
        return 0U;
    }
    return (uint16_t)(_sp_percent * 10.0f + 0.5f);
}

static int _apply_can_timings(const can_tx_ctx_t *const _p_ctx)
{
    const struct device *dev = _p_ctx->p_can_dev;
    struct can_timing    timing = {0};
    uint16_t             sp_nom = _sp_percent_to_permille(_p_ctx->sample_point);
    int                  ret;

    /* 1. Номинальная фаза (Classic CAN и арбитраж CAN FD) */
    ret = can_calc_timing(dev, &timing, _p_ctx->nominal_baud, sp_nom);
    if (ret < 0) {
        LOG_ERR("CAN %s: calc timing failed (baud=%u, sp=%.1f%%, err=%d)",
                dev->name, _p_ctx->nominal_baud, (double)_p_ctx->sample_point, ret);
        return ret;
    }

    ret = can_set_timing(dev, &timing);
    if (ret != 0) {
        LOG_ERR("CAN %s: set timing failed (err=%d)", dev->name, ret);
        return ret;
    }

    /* 2. Фаза данных CAN FD (BRS) */
    #if defined(CONFIG_CAN_FD_MODE)
    if (_p_ctx->supports_fd && _p_ctx->data_baud > 0) {
        struct can_timing timing_data = {0};
        uint16_t          sp_data = _sp_percent_to_permille(_p_ctx->data_sample_point);

        ret = can_calc_timing_data(dev, &timing_data, _p_ctx->data_baud, sp_data);
        if (ret < 0) {
            LOG_ERR("CAN %s: calc data timing failed (baud=%u, sp_data=%.1f%%, err=%d)",
                    dev->name, _p_ctx->data_baud, (double)_p_ctx->data_sample_point, ret);
            return ret;
        }

        ret = can_set_timing_data(dev, &timing_data);
        if (ret != 0) {
            LOG_ERR("CAN %s: set data timing failed (err=%d)", dev->name, ret);
            return ret;
        }
    }
    #endif

    return 0;
}

static void _can_sp_listener_cb(const struct zbus_channel *const _p_chan)
{
    const canfd_sp_t *p_msg = (const canfd_sp_t *)zbus_chan_const_msg(_p_chan);

    for (uint8_t i = 0; i < NUM_CAN_CHANNELS; i++) {
        const struct device *dev = can_contexts[i].p_can_dev;
        if (dev == NULL || !device_is_ready(dev)) continue;

        float new_sp_nom  = p_msg->value[i];        
        bool nom_changed  = (_sp_percent_to_permille(new_sp_nom)  != _sp_percent_to_permille(can_contexts[i].sample_point));
#if defined(CONFIG_CAN_FD_MODE)        
        float new_sp_data = p_msg->value[i + NUM_CAN_CHANNELS];
        bool data_changed = (_sp_percent_to_permille(new_sp_data) != _sp_percent_to_permille(can_contexts[i].data_sample_point));
#endif
        if (false
            || nom_changed 
#if defined(CONFIG_CAN_FD_MODE)                    
            || (data_changed && can_contexts[i].supports_fd)
#endif
        )
        {
            float prev_sp_nom  = can_contexts[i].sample_point;
            can_contexts[i].sample_point      = new_sp_nom;
#if defined(CONFIG_CAN_FD_MODE)
            float prev_sp_data = can_contexts[i].data_sample_point;            
            can_contexts[i].data_sample_point = new_sp_data;
#endif
            can_stop(dev);
            if (_apply_can_timings(&can_contexts[i]) != 0) 
            {
                /* При неудачном расчете таймингов откатываем на рабочие значения */
                can_contexts[i].sample_point      = prev_sp_nom;
                SERVER_CH_SET_NO_NOTIFY(can_contexts[i].sp_ch_id,      prev_sp_nom);
#if defined(CONFIG_CAN_FD_MODE)
                can_contexts[i].data_sample_point = prev_sp_data;
                SERVER_CH_SET_NO_NOTIFY(can_contexts[i].sp_data_ch_id, prev_sp_data);
#endif                          
                _apply_can_timings(&can_contexts[i]);
            }

            if (can_contexts[i].is_on) {
                can_start(dev);
            }
        }
    }
}


static void _can_state_listener_cb(const struct zbus_channel *const _p_chan)
{
    const canfd_state_t *p_msg = (const canfd_state_t *)zbus_chan_const_msg(_p_chan);

    for (uint8_t i = 0; i < NUM_CAN_CHANNELS; i++)
    {
        const struct device *dev = can_contexts[i].p_can_dev;
        if (dev == NULL || !device_is_ready(dev)) continue;

        if (p_msg->value[i] != can_contexts[i].is_on)
        {
            can_contexts[i].is_on = p_msg->value[i];
            if (can_contexts[i].is_on) {
                can_start(dev);
                SERVER_CH_SET(can_contexts[i].status_ch_id, (uint32_t)CAN_ACTIVE);
            } else {
                can_stop(dev);
                SERVER_CH_SET(can_contexts[i].status_ch_id, (uint32_t)CAN_STOPPED);
            }
        }

        if (p_msg->value[i + NUM_CAN_CHANNELS] != can_contexts[i].listen_only)
        {
            can_stop(dev);
            can_contexts[i].listen_only = p_msg->value[i + NUM_CAN_CHANNELS];

            can_mode_t mode = CAN_MODE_NORMAL;
            #if defined(CONFIG_CAN_FD_MODE)
            if (can_contexts[i].supports_fd) {
                mode = CAN_MODE_FD;
            }
            #endif

            if (can_contexts[i].listen_only) {
                mode |= CAN_MODE_LISTENONLY;
            }

            if (can_set_mode(dev, mode) == 0 && can_contexts[i].is_on) {
                can_start(dev);
                SERVER_CH_SET(can_contexts[i].status_ch_id, (uint32_t)CAN_ACTIVE);
            } else {
                SERVER_CH_SET(can_contexts[i].status_ch_id, (uint32_t)CAN_STOPPED);
            }
        }
    }
}

static void _can_baud_listener_cb(const struct zbus_channel *const _p_chan)
{
    const canfd_brate_t *p_msg = (const canfd_brate_t *)zbus_chan_const_msg(_p_chan);

    for (uint8_t i = 0; i < NUM_CAN_CHANNELS; i++)
    {
        const struct device *dev = can_contexts[i].p_can_dev;
        if (dev == NULL || !device_is_ready(dev)) continue;

        bool nom_changed  = (p_msg->value[i] != can_contexts[i].nominal_baud);
        bool data_changed = (p_msg->value[i + NUM_CAN_CHANNELS] != can_contexts[i].data_baud);

        if (nom_changed || (data_changed && can_contexts[i].supports_fd))
        {
            can_contexts[i].nominal_baud = p_msg->value[i];
            can_contexts[i].data_baud    = p_msg->value[i + NUM_CAN_CHANNELS];

            can_stop(dev);        
            can_set_bitrate(dev, can_contexts[i].nominal_baud);

            #if defined(CONFIG_CAN_FD_MODE)
            if (can_contexts[i].supports_fd && can_contexts[i].data_baud > 0) {
                can_set_bitrate_data(dev, can_contexts[i].data_baud);
            }
            #endif

            if (can_contexts[i].is_on) {
                can_start(dev);
            }
        }
    }
}

static void _can_tx_done_cb(const struct device *const _p_dev,
                            const int                  _err,
                            void *const                _p_user_data)
{
    ARG_UNUSED(_p_user_data);
    if (_err != 0) {
        LOG_WRN("CAN %s TX error: %d", _p_dev->name, _err);
    }
}

static void _can_tx_hdlr(struct k_work *const _p_work)
{
    ARG_UNUSED(_p_work);
    system_can_message_t msg;
    bool has_more = false;

    do
    {
        has_more = false;

        for (uint8_t i = 0; i < NUM_CAN_CHANNELS; i++)
        {
            while (k_msgq_get(can_contexts[i].p_tx_msgq, &msg, K_NO_WAIT) == 0)
            {
                const struct device *dev = can_contexts[i].p_can_dev;
                if (dev == NULL || !device_is_ready(dev)) continue;

                struct can_frame frame = {0};
                frame.id    = msg.id;
                frame.flags = msg.flags;

                #if defined(CONFIG_CAN_FD_MODE)
                if (can_contexts[i].supports_fd && (msg.flags & CAN_FRAME_FDF)) {
                    size_t copy_len = MIN((size_t)msg.dlc, sizeof(frame.data));
                    frame.dlc = can_bytes_to_dlc(copy_len);
                    memcpy(frame.data, msg.data, copy_len);
                } else
                #endif
                {
                    size_t copy_len = MIN((size_t)msg.dlc, 8U);
                    frame.flags &= ~(CAN_FRAME_FDF | CAN_FRAME_BRS);
                    frame.dlc = (uint8_t)copy_len;
                    memcpy(frame.data, msg.data, copy_len);
                }

                int ret = can_send(dev, &frame, K_MSEC(CAN_TX_TMO_MS),
                                   _can_tx_done_cb, (void *)&can_contexts[i]);
                if (ret != 0) {
                    LOG_WRN("CAN %s send failed (err %d)", dev->name, ret);
                }

                has_more = true;
            }

            can_tx_poll_events[i].state = K_POLL_STATE_NOT_READY;
        }
    } while (has_more);

    app_worker_poll_submit(&can_task, can_tx_poll_events, ARRAY_SIZE(can_tx_poll_events), CAN_K_WORK);
}

static void _can_rx_hdlr(struct k_work *const _p_work)
{
    ARG_UNUSED(_p_work);
    struct can_frame     frame;
    system_can_message_t msg;

    for (uint8_t i = 0; i < NUM_CAN_CHANNELS; i++)
    {
        while (k_msgq_get(can_contexts[i].p_rx_msgq, &frame, K_NO_WAIT) == 0)
        {
            msg.id    = frame.id;
            msg.flags = frame.flags;

            #if defined(CONFIG_CAN_FD_MODE)
            size_t real_len = (frame.flags & CAN_FRAME_FDF) ? can_dlc_to_bytes(frame.dlc) : frame.dlc;
            #else
            size_t real_len = frame.dlc;
            #endif

            size_t copy_len = MIN(real_len, sizeof(msg.data));
            msg.dlc = (uint8_t)copy_len;

            memset(msg.data, 0, sizeof(msg.data));
            memcpy(msg.data, frame.data, copy_len);

            zbus_chan_pub(can_contexts[i].p_rx_zbus_chan, &msg, K_NO_WAIT);
        }
    }
}

static void _can_rx_cb(const struct device *const _p_dev,
                       struct can_frame *const    _p_frame,
                       void *const                _p_user_data)
{
    ARG_UNUSED(_p_dev);
    can_tx_ctx_t *p_ctx = (can_tx_ctx_t *)_p_user_data;

    if (p_ctx != NULL) {
        k_msgq_put(p_ctx->p_rx_msgq, _p_frame, K_NO_WAIT);
        app_worker_submit(&can_rx_task, CAN_K_WORK);
    }
}

static int _dev_can_init(void)
{
    const struct can_filter std_filter = { .flags = 0,              .id = 0, .mask = 0 };
    const struct can_filter ext_filter = { .flags = CAN_FILTER_IDE, .id = 0, .mask = 0 };

    k_work_init(&can_rx_task, _can_rx_hdlr);

    for (uint8_t i = 0; i < NUM_CAN_CHANNELS; i++)
    {                
        const struct device *p_dev = can_contexts[i].p_can_dev;

        if (!device_is_ready(p_dev)) {
            LOG_ERR("CAN device %s is not ready!", p_dev->name);
            continue;
        }

        can_mode_t caps = 0;
        can_get_capabilities(p_dev, &caps);
        can_contexts[i].supports_fd = IS_ENABLED(CONFIG_CAN_FD_MODE) && ((caps & CAN_MODE_FD) != 0);

        /* Передаем индекс `i` (0..NUM_CAN_CHANNELS-1) в user_data */
        can_init_state_change_callback(&can_contexts[i].state_cb, _can_state_change_cb);
        if (can_add_state_change_callback(p_dev, &can_contexts[i].state_cb) != 0) {
            LOG_ERR("Failed to add state change callback for %s", p_dev->name);
        }
        SERVER_CH_SET(can_contexts[i].status_ch_id, (uint32_t)CAN_STOPPED);
        can_stop(p_dev);
        
        SERVER_CH_SET_NO_NOTIFY(can_contexts[i].listen_ch_id, (bool)false);
        can_contexts[i].listen_only = false;

        can_mode_t init_mode = CAN_MODE_NORMAL;
        #if defined(CONFIG_CAN_FD_MODE)
        if (can_contexts[i].supports_fd) {
            init_mode = CAN_MODE_FD;
        }
        #endif

        if (can_set_mode(p_dev, init_mode) != 0) {
            LOG_ERR("Failed to set CAN mode for %s", p_dev->name);
            continue;
        }

        if (can_add_rx_filter(p_dev, _can_rx_cb, (void *)&can_contexts[i], &std_filter) < 0) {
            LOG_ERR("Failed to add STD RX filter for %s", p_dev->name);
        }

        if (can_add_rx_filter(p_dev, _can_rx_cb, (void *)&can_contexts[i], &ext_filter) < 0) {
            LOG_ERR("Failed to add EXT RX filter for %s", p_dev->name);
        }
        
        _apply_can_timings(&can_contexts[i]);

        if (can_start(p_dev) != 0) {
            LOG_ERR("Failed to start CAN device %s", p_dev->name);
            SERVER_CH_SET_NO_NOTIFY(can_contexts[i].state_ch_id, (bool)false);
            can_contexts[i].is_on = false;
            continue;
        }
        


        SERVER_CH_SET_NO_NOTIFY(can_contexts[i].state_ch_id, (bool)true);
        can_contexts[i].is_on = true;
        SERVER_CH_SET(can_contexts[i].status_ch_id, (uint32_t)CAN_ACTIVE);

        /* Синхронизируем начальные скорости из DTS в шину параметров */
        SERVER_CH_SET_NO_NOTIFY(can_contexts[i].baud_nom_id,  can_contexts[i].nominal_baud);
#if defined(CONFIG_CAN_FD_MODE)
        SERVER_CH_SET_NO_NOTIFY(can_contexts[i].baud_data_id, can_contexts[i].data_baud);
        SERVER_CH_SET_NO_NOTIFY(can_contexts[i].sp_data_ch_id, can_contexts[i].data_sample_point);
#endif
        SERVER_CH_SET_NO_NOTIFY(can_contexts[i].sp_ch_id, can_contexts[i].sample_point);

        k_poll_event_init(&can_tx_poll_events[i],
                          K_POLL_TYPE_MSGQ_DATA_AVAILABLE,
                          K_POLL_MODE_NOTIFY_ONLY,
                          (void *)can_contexts[i].p_tx_msgq);

        LOG_INF("CAN %s initialized (Mode: %s, Nom: %u, Data: %u)", 
                p_dev->name,
                can_contexts[i].supports_fd ? "CAN FD" : "Classic CAN",
                can_contexts[i].nominal_baud,
                can_contexts[i].data_baud);
    }

    k_work_poll_init(&can_task, _can_tx_hdlr);
    app_worker_poll_submit(&can_task, can_tx_poll_events, ARRAY_SIZE(can_tx_poll_events), CAN_K_WORK);

    return 0;
}

/***************************************************************************************************
 *                                  SYS_INIT & CHANNEL DEFINES
 **************************************************************************************************/
SYS_INIT(_dev_can_init, CAN_DEAMON_INIT_LEVEL, CAN_DEAMON_INIT_PRIOR);

#ifdef CAN1_NODE
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(CAN1_TX, &can1_tx_msgq, CAN_MSG_DATA);
SERVER_IN_CHANNEL_DEFINE(CAN1_RX, &can1_rx_chan, 0, CAN_MSG_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN1_SP, &can_sp_chan, CAN_IDX_1, FLOAT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN1_STATE,     &can_state_chan,  CAN_IDX_1,                    BOOL_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN1_LIST,      &can_state_chan,  CAN_IDX_1 + NUM_CAN_CHANNELS, BOOL_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN1_BAUD_NOM,  &can_brate_chan,  CAN_IDX_1,                    UINT_DATA);
#if defined(CONFIG_CAN_FD_MODE)
SERVER_SETTING_CHANNEL_DEFINE(CAN1_BAUD_DATA, &can_brate_chan,  CAN_IDX_1 + NUM_CAN_CHANNELS, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN1_SP_DATA,   &can_sp_chan,     CAN_IDX_1 + NUM_CAN_CHANNELS, FLOAT_DATA);
#endif
SERVER_SETTING_CHANNEL_DEFINE(CAN1_STATUS,    &can_status_chan, CAN_IDX_1,                    UINT_DATA);
#endif

#ifdef CAN2_NODE
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(CAN2_TX, &can2_tx_msgq, CAN_MSG_DATA);
SERVER_IN_CHANNEL_DEFINE(CAN2_RX, &can2_rx_chan, 0, CAN_MSG_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN2_SP, &can_sp_chan, CAN_IDX_2, FLOAT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN2_STATE,     &can_state_chan,  CAN_IDX_2,                    BOOL_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN2_LIST,      &can_state_chan,  CAN_IDX_2 + NUM_CAN_CHANNELS, BOOL_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN2_BAUD_NOM,  &can_brate_chan,  CAN_IDX_2,                    UINT_DATA);
#if defined(CONFIG_CAN_FD_MODE)
SERVER_SETTING_CHANNEL_DEFINE(CAN2_BAUD_DATA, &can_brate_chan,  CAN_IDX_2 + NUM_CAN_CHANNELS, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN2_SP_DATA,   &can_sp_chan,     CAN_IDX_2 + NUM_CAN_CHANNELS, FLOAT_DATA);
#endif
SERVER_SETTING_CHANNEL_DEFINE(CAN2_STATUS,    &can_status_chan, CAN_IDX_2,                    UINT_DATA);
#endif

#ifdef CAN3_NODE
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(CAN3_TX, &can3_tx_msgq, CAN_MSG_DATA);
SERVER_IN_CHANNEL_DEFINE(CAN3_RX, &can3_rx_chan, 0, CAN_MSG_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN3_SP, &can_sp_chan, CAN_IDX_3, FLOAT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN3_STATE,     &can_state_chan,  CAN_IDX_3,                    BOOL_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN3_LIST,      &can_state_chan,  CAN_IDX_3 + NUM_CAN_CHANNELS, BOOL_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN3_BAUD_NOM,  &can_brate_chan,  CAN_IDX_3,                    UINT_DATA);
#if defined(CONFIG_CAN_FD_MODE)
SERVER_SETTING_CHANNEL_DEFINE(CAN3_BAUD_DATA, &can_brate_chan,  CAN_IDX_3 + NUM_CAN_CHANNELS, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN3_SP_DATA,   &can_sp_chan,     CAN_IDX_3 + NUM_CAN_CHANNELS, FLOAT_DATA);
#endif
SERVER_SETTING_CHANNEL_DEFINE(CAN3_STATUS,    &can_status_chan, CAN_IDX_3,                    UINT_DATA);
#endif

#endif /* defined(CAN1_NODE) || defined(CAN2_NODE) || defined(CAN3_NODE) */