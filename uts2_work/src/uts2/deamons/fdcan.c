/**
 *  @file       dev_can_init.c
 *  @headerfile app_worker.h
 *  @headerfile system_bus_model.h
 *  @headerfile system_define.h
 *
 *  @date       2026.12.17
 *  @author     <Author Name> (<email>)
 *
 *  @brief      Инициализация и управление каналами CAN FD
 *  @details    Модуль отвечает за инициализацию контроллеров FDCAN, настройку фильтров приёма,
 *              асинхронную передачу и приём кадров через очереди сообщений Zephyr и каналы zbus,
 *              а также динамическое изменение состояния каналов и скоростей обмена.
 */
/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/

#include "app_worker.h"
#include "system_bus_model.h"
#include "system_define.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/drivers/can.h>
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/iterable_sections.h>
#include <zephyr/sys/util.h>
#include <zephyr/zbus/zbus.h>

/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/

#define DT_DRV_COMPAT    zephyr_can_instance
#define NUM_CAN_CHANNELS 3
#define CAN_MSGQ_LEN     15
#define CAN_MSGQ_ALIGN   4
#define CAN_TX_TMO_MS    50

/***************************************************************************************************
 *                                          PRIVATE TYPES
 **************************************************************************************************/

/// @brief Конфигурация экземпляра CAN-контроллера
typedef struct
{
    const struct device *p_can_dev; ///< Указатель на устройство CAN в Zephyr
} can_inst_cfg_t;

/// @brief Состояние активности и режима прослушивания всех каналов CAN FD
typedef struct
{
    bool value[NUM_CAN_CHANNELS * 2]; ///< Флаги состояния (вкл/выкл и listen-only)
} canfd_state_t;

/// @brief Скорости номинальной и быстрой фаз всех каналов CAN FD
typedef struct
{
    uint32_t value[NUM_CAN_CHANNELS * 2]; ///< Значения скоростей (бит/с)
} canfd_brate_t;

typedef struct
{
    uint32_t value[NUM_CAN_CHANNELS]; ///< Значения скоростей (бит/с)
} canfd_status_t;


/// @brief Контекст приёмопередачи канала CAN
typedef struct
{
    const struct device *p_can_dev;    ///< Указатель на устройство CAN
    struct k_msgq       *p_tx_msgq;    ///< Очередь сообщений на отправку
    struct k_msgq       *p_rx_msgq;    ///< Очередь принятых кадров
    uint32_t             nominal_baud; ///< Номинальная скорость (бит/с)
    uint32_t             data_baud;    ///< Скорость фазы данных CAN FD (бит/с)
    bool                 is_on;        ///< Состояние интерфейса
    bool                 listen_only;
} can_tx_ctx_t;

/***************************************************************************************************
 *                                   PRIVATE FUNCTION PROTOTYPES
 **************************************************************************************************/

/// @brief Обработчик изменения состояния и режима работы каналов CAN по каналу zbus
static void _can_state_listener_cb(const struct zbus_channel *const _p_chan);

/// @brief Обработчик изменения скоростей каналов CAN по каналу zbus
static void _can_baud_listener_cb(const struct zbus_channel *const _p_chan);

/// @brief Колбэк завершения асинхронной отправки кадра CAN
static void _can_tx_done_cb(const struct device *const _p_dev,
                            const int                  _err,
                            void *const                _p_user_data);

/// @brief Обработчик рабочей очереди для отправки сообщений из TX-очередей всех каналов
static void _can_tx_hdlr(struct k_work *const _p_work);

/// @brief Обработчик рабочей очереди для пересылки принятых кадров в каналы zbus
static void _can_rx_hdlr(struct k_work *const _p_work);

/// @brief Колбэк приёма кадра CAN из драйвера
static void _can_rx_cb(const struct device *const _p_dev,
                       struct can_frame *const    _p_frame,
                       void *const                _p_user_data);

/// @brief Инициализация всех контроллеров CAN, фильтров приёма и задач обработки
static int _dev_can_init(void);

/***************************************************************************************************
 *                                          PRIVATE DATA
 **************************************************************************************************/

LOG_MODULE_REGISTER(dev_can_init, LOG_LEVEL_INF);

// Очереди сообщений для каждого канала CAN
K_MSGQ_DEFINE(can1_tx_msgq, sizeof(system_can_message_t), CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);
K_MSGQ_DEFINE(can2_tx_msgq, sizeof(system_can_message_t), CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);
K_MSGQ_DEFINE(can3_tx_msgq, sizeof(system_can_message_t), CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);
K_MSGQ_DEFINE(can1_rx_msgq, sizeof(struct can_frame),      CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);
K_MSGQ_DEFINE(can2_rx_msgq, sizeof(struct can_frame),      CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);
K_MSGQ_DEFINE(can3_rx_msgq, sizeof(struct can_frame),      CAN_MSGQ_LEN, CAN_MSGQ_ALIGN);

static SYSTEM_BUS_ID can_state_channel[] =
{
    CAN1_STATE,
    CAN2_STATE,
    CAN3_STATE,
};

static SYSTEM_BUS_ID can_listen_channel[] =
{
    CAN1_LIST,
    CAN2_LIST,
    CAN3_LIST,
};

static SYSTEM_BUS_ID can_status_channel[] =
{
    CAN1_STATUS,
    CAN2_STATUS,
    CAN3_STATUS,
};

/// @brief Массив контекстов приёмопередачи каналов CAN
static can_tx_ctx_t can_contexts[] =
{
    {
        .p_can_dev    = DEVICE_DT_GET(DT_NODELABEL(fdcan1)),
        .p_tx_msgq    = &can1_tx_msgq,
        .p_rx_msgq    = &can1_rx_msgq,
        .nominal_baud = DT_PROP_OR(DT_NODELABEL(fdcan1), bitrate, 0),
        .data_baud    = DT_PROP_OR(DT_NODELABEL(fdcan1), bitrate_data, 0),
    },
    {
        .p_can_dev    = DEVICE_DT_GET(DT_NODELABEL(fdcan2)),
        .p_tx_msgq    = &can2_tx_msgq,
        .p_rx_msgq    = &can2_rx_msgq,
        .nominal_baud = DT_PROP_OR(DT_NODELABEL(fdcan2), bitrate, 0),
        .data_baud    = DT_PROP_OR(DT_NODELABEL(fdcan2), bitrate_data, 0),
    },
    {
        .p_can_dev    = DEVICE_DT_GET(DT_NODELABEL(fdcan3)),
        .p_tx_msgq    = &can3_tx_msgq,
        .p_rx_msgq    = &can3_rx_msgq,
        .nominal_baud = DT_PROP_OR(DT_NODELABEL(fdcan3), bitrate, 0),
        .data_baud    = DT_PROP_OR(DT_NODELABEL(fdcan3), bitrate_data, 0),
    },
};

static struct k_work       can_rx_task           __attribute__((section("DTCM"))); ///< Задача обработки приёма
static struct k_poll_event can_tx_poll_events[3] __attribute__((section("DTCM"))); ///< События поллинга TX-очередей
static struct k_work_poll  can_task              __attribute__((section("DTCM"))); ///< Задача поллинга TX-очередей


// Слушатели и каналы zbus
ZBUS_LISTENER_DEFINE(can_state_listener, _can_state_listener_cb);
ZBUS_LISTENER_DEFINE(can_baud_listener,  _can_baud_listener_cb);


ZBUS_CHAN_DEFINE(can_status_chan,
                 canfd_status_t,
                 NULL,
                 NULL,
                 ZBUS_OBSERVERS_EMPTY,
                 ZBUS_MSG_INIT(0)
                );

ZBUS_CHAN_DEFINE(can_state_chan,
                 canfd_state_t,
                 NULL,
                 NULL,
                 can_state_listener,
                 ZBUS_MSG_INIT(0)
                );

ZBUS_CHAN_DEFINE(can_brate_chan,
                 canfd_brate_t,
                 NULL,
                 NULL,
                 can_baud_listener,
                 ZBUS_MSG_INIT(0)
                );

ZBUS_CHAN_DEFINE(can1_rx_chan,
                 system_can_message_t,
                 NULL,
                 NULL,
                 ZBUS_OBSERVERS_EMPTY,
                 ZBUS_MSG_INIT(0)
                );

ZBUS_CHAN_DEFINE(can2_rx_chan,
                 system_can_message_t,
                 NULL,
                 NULL,
                 ZBUS_OBSERVERS_EMPTY,
                 ZBUS_MSG_INIT(0)
                );

ZBUS_CHAN_DEFINE(can3_rx_chan,
                 system_can_message_t,
                 NULL,
                 NULL,
                 ZBUS_OBSERVERS_EMPTY,
                 ZBUS_MSG_INIT(0)
                );

/***************************************************************************************************
 *                                           PUBLIC DATA
 **************************************************************************************************/

/***************************************************************************************************
 *                                          EXTERNAL DATA
 **************************************************************************************************/

/***************************************************************************************************
 *                                  EXTERNAL FUNCTION PROTOTYPES
 **************************************************************************************************/

/***************************************************************************************************
 *                                        PRIVATE FUNCTIONS
 **************************************************************************************************/
static void can_state_change_cb(const struct device *dev, 
                                enum can_state state, 
                                struct can_bus_err_cnt err_cnt, 
                                void *user_data)
{
    int ch = (int)(intptr_t)user_data -1;

    // Преобразуем состояние в текст для логов и SCPI
    CAN_STATUS_t status = CAN_UNKNOWN;
    
    switch (state) 
    {
        case CAN_STATE_ERROR_ACTIVE:  status = CAN_ACTIVE;  break;
        case CAN_STATE_ERROR_WARNING: status = CAN_WARNING; break;
        case CAN_STATE_ERROR_PASSIVE: status = CAN_PASSIVE; break;
        case CAN_STATE_BUS_OFF:       status = CAN_BUS_OFF; break;                         
        case CAN_STATE_STOPPED:       status = CAN_STOPPED; break;
        default:
            break;
    }
    SERVER_CH_SET(can_status_channel[ch], (uint32_t) status);
}


/**
 *  @brief      Обработчик изменения состояния и режима работы каналов CAN по каналу zbus
 *  @details    Применяет новые состояния включения/выключения и режима listen-only
 *              при изменении соответствующих полей в сообщении канала zbus.
 *
 *  @param      _p_chan - указатель на канал zbus с обновлённой конфигурацией состояний.
 */
static void _can_state_listener_cb(const struct zbus_channel *const _p_chan)
{
    const canfd_state_t *p_msg = NULL;
    uint8_t              i     = 0;
    can_mode_t           mode  = CAN_MODE_FD;

    p_msg = (const canfd_state_t *)zbus_chan_const_msg(_p_chan);

    for (i = 0; i < NUM_CAN_CHANNELS; i++)
    {
        if (p_msg->value[i] != can_contexts[i].is_on)
        {
            can_contexts[i].is_on = p_msg->value[i];
            if (p_msg->value[i] == true)
            {
                can_start(can_contexts[i].p_can_dev);
                SERVER_CH_SET(can_status_channel[i], (uint32_t)CAN_ACTIVE);
            }
            else
            {
                can_stop(can_contexts[i].p_can_dev);
                SERVER_CH_SET(can_status_channel[i], (uint32_t)CAN_STOPPED);
            }
        }
        if (p_msg->value[i + NUM_CAN_CHANNELS] != can_contexts[i].listen_only)
        {            
            can_stop(can_contexts[i].p_can_dev);
            can_contexts[i].listen_only = p_msg->value[i + NUM_CAN_CHANNELS];
            if (can_contexts[i].listen_only == true)
            {
                mode |= CAN_MODE_LISTENONLY;
            }

            if (true
                && can_set_mode(can_contexts[i].p_can_dev, mode) == 0
                && can_contexts[i].is_on  == true
            )
            {
                can_start(can_contexts[i].p_can_dev);
                SERVER_CH_SET(can_status_channel[i], (uint32_t)CAN_ACTIVE);
            }
            else 
            {
                SERVER_CH_SET(can_status_channel[i], (uint32_t)CAN_STOPPED);
            }
        }
    }

}

/**
 *  @brief      Обработчик изменения скоростей каналов CAN по каналу zbus
 *  @details    Останавливает контроллер, обновляет номинальную скорость и скорость фазы данных
 *              для каналов, у которых изменились настройки, после чего запускает контроллер снова.
 *
 *  @param      _p_chan - указатель на канал zbus с обновлённой конфигурацией скоростей.
 */
static void _can_baud_listener_cb(const struct zbus_channel *const _p_chan)
{
    const canfd_brate_t *p_msg = NULL;
    uint8_t              i     = 0;

    p_msg = (const canfd_brate_t *)zbus_chan_const_msg(_p_chan);

    for (i = 0; i < NUM_CAN_CHANNELS; i++)
    {
        if (false            
            || p_msg->value[i] != can_contexts[i].nominal_baud
            || p_msg->value[i + NUM_CAN_CHANNELS] != can_contexts[i].data_baud            
           )
        {
            can_contexts[i].nominal_baud = p_msg->value[i];
            can_contexts[i].data_baud    = p_msg->value[i + NUM_CAN_CHANNELS];

            can_stop(can_contexts[i].p_can_dev);        
            can_set_bitrate(can_contexts[i].p_can_dev, can_contexts[i].nominal_baud);
            can_set_bitrate_data(can_contexts[i].p_can_dev, can_contexts[i].data_baud);
            can_start(can_contexts[i].p_can_dev);
        }
    }
}

/**
 *  @brief      Колбэк завершения асинхронной отправки кадра CAN
 *  @details    Передаётся в функцию can_send для асинхронной постановки кадров в аппаратные
 *              TX-мейлбоксы без блокирующего ожидания подтверждения ACK на шине.
 *
 *  @param      _p_dev       - указатель на устройство CAN.
 *  @param      _err         - код результата отправки (0 при успехе).
 *  @param      _p_user_data - указатель на пользовательский контекст (не используется).
 */
static void _can_tx_done_cb(const struct device *const _p_dev,
                            const int                  _err,
                            void *const                _p_user_data)
{
    ARG_UNUSED(_p_user_data);

    if (_err != 0)
    {
        LOG_WRN("CAN %s TX error: %d", _p_dev->name, _err);
    }
}

/**
 *  @brief      Обработчик рабочей очереди для отправки сообщений
 *  @details    Выгружает сообщения из TX-очередей всех каналов в аппаратные мейлбоксы
 *              и повторно ставит задачу на поллинг очередей.
 *
 *  @param      _p_work - указатель на структуру работы Zephyr (не используется).
 *
 *  @todo       Проверить корректность длины копирования msg.dlc при передаче CAN FD кадров (> 8 байт).
 */
static void _can_tx_hdlr(struct k_work *const _p_work)
{
    system_can_message_t msg;
    struct can_frame     frame;
    uint8_t              i        = 0;
    int                  ret      = 0;
    bool                 has_more = false;

    ARG_UNUSED(_p_work);

    do
    {
        has_more = false;

        for (i = 0; i < NUM_CAN_CHANNELS; i++)
        {
            while (k_msgq_get(can_contexts[i].p_tx_msgq, &msg, K_NO_WAIT) == 0)
            {
                frame.id    = msg.id;
                frame.flags = msg.flags;
                frame.dlc   = msg.dlc;
                memcpy(frame.data, msg.data, msg.dlc);

                // Загружаем в свободный аппаратный мейлбокс, при занятости ждём до 50 мс
                ret = can_send(can_contexts[i].p_can_dev,
                               &frame,
                               K_MSEC(CAN_TX_TMO_MS),
                               _can_tx_done_cb,
                               (void *)&can_contexts[i]);
                if (ret != 0)
                {
                    LOG_WRN("CAN %s send failed (err %d)",
                            can_contexts[i].p_can_dev->name,
                            ret);
                }

                has_more = true;
            }

            can_tx_poll_events[i].state = K_POLL_STATE_NOT_READY;
        }
    }
    while (has_more);

    app_worker_poll_submit(&can_task,
                           can_tx_poll_events,
                           ARRAY_SIZE(can_tx_poll_events),
                           CAN_K_WORK);
}

/**
 *  @brief      Обработчик рабочей очереди для приёма сообщений
 *  @details    Извлекает все накопленные кадры из RX-очередей каждого канала
 *              и публикует их в соответствующие каналы zbus.
 *
 *  @param      _p_work - указатель на структуру работы Zephyr (не используется).
 */
static void _can_rx_hdlr(struct k_work *const _p_work)
{
    struct can_frame     frame;
    system_can_message_t msg;

    ARG_UNUSED(_p_work);

    // Проверяем RX-очередь CAN 1
    while (k_msgq_get(&can1_rx_msgq, &frame, K_NO_WAIT) == 0)
    {
        msg.id    = frame.id;
        msg.flags = frame.flags;
        msg.dlc   = frame.dlc;
        memcpy(msg.data, frame.data, sizeof(msg.data));
        zbus_chan_pub(&can1_rx_chan, &msg, K_NO_WAIT);
    }

    // Проверяем RX-очередь CAN 2
    while (k_msgq_get(&can2_rx_msgq, &frame, K_NO_WAIT) == 0)
    {
        msg.id    = frame.id;
        msg.flags = frame.flags;
        msg.dlc   = frame.dlc;
        memcpy(msg.data, frame.data, sizeof(msg.data));
        zbus_chan_pub(&can2_rx_chan, &msg, K_NO_WAIT);
    }

    // Проверяем RX-очередь CAN 3
    while (k_msgq_get(&can3_rx_msgq, &frame, K_NO_WAIT) == 0)
    {
        msg.id    = frame.id;
        msg.flags = frame.flags;
        msg.dlc   = frame.dlc;
        memcpy(msg.data, frame.data, sizeof(msg.data));
        zbus_chan_pub(&can3_rx_chan, &msg, K_NO_WAIT);
    }
}

/**
 *  @brief      Колбэк приёма кадра CAN из драйвера
 *  @details    Помещает принятый кадр в программную очередь канала и планирует задачу обработки.
 *
 *  @param      _p_dev       - указатель на устройство CAN (не используется).
 *  @param      _p_frame     - указатель на принятый кадр CAN.
 *  @param      _p_user_data - указатель на контекст канала типа can_tx_ctx_t.
 */
static void _can_rx_cb(const struct device *const _p_dev,
                       struct can_frame *const    _p_frame,
                       void *const                _p_user_data)
{
    can_tx_ctx_t *p_ctx = NULL;

    ARG_UNUSED(_p_dev);

    p_ctx = (can_tx_ctx_t *)_p_user_data;

    if (p_ctx != NULL)
    {
        // Кладём сырой кадр в программную очередь приёма
        k_msgq_put(p_ctx->p_rx_msgq, _p_frame, K_NO_WAIT);

        // Передаём задачу на обработку приёма в рабочую очередь
        app_worker_submit(&can_rx_task, CAN_K_WORK);
    }
}

/**
 *  @brief      Инициализация подсистемы CAN
 *  @details    Инициализирует контексты и устройства CAN, устанавливает режим CAN FD,
 *              добавляет стандартный и расширенный фильтры приёма, запускает контроллеры
 *              и настраивает поллинг очередей передачи.
 *
 *  @return     Код результата инициализации (0 при успешном завершении).
 */
static int _dev_can_init(void)
{
    const struct device * p_cfg         = NULL;
    uint8_t               i             = 0;
    int                   ret           = 0;
    int                   filter_id_std = 0;
    int                   filter_id_ext = 0;
    int                   init_res      = 0;
    struct can_filter     std_filter    =
    {
        .flags = 0,
        .id    = 0,
        .mask  = 0,
    };
    struct can_filter     ext_filter    =
    {
        .flags = CAN_FILTER_IDE,
        .id    = 0,
        .mask  = 0,
    };

    k_work_init(&can_rx_task, _can_rx_hdlr);

    for (i = 0; i < NUM_CAN_CHANNELS; i++)
    {                
        p_cfg = can_contexts[i].p_can_dev;

        if (!device_is_ready(p_cfg))
        {
            LOG_ERR("CAN device %s is not ready!", p_cfg->name);
            continue;
        }
        can_set_state_change_callback(p_cfg, can_state_change_cb, (void *)(intptr_t)(i + 1));
        SERVER_CH_SET(can_status_channel[i], (uint32_t)CAN_STOPPED);
        can_stop(p_cfg);
        
        SERVER_CH_SET_NO_NOTIFY(can_listen_channel[i], (bool)false);
        can_contexts[i].listen_only = true;

        ret = can_set_mode(p_cfg, CAN_MODE_FD);
        if (ret != 0)
        {
            LOG_ERR("Failed to set CAN mode for %s (err %d)", p_cfg->name, ret);
            continue;
        }

        filter_id_std = can_add_rx_filter(p_cfg,
                                          _can_rx_cb,
                                          (void *)&can_contexts[i],
                                          &std_filter);
        if (filter_id_std < 0)
        {
            LOG_ERR("Failed to add standard RX filter for %s (err %d)",
                    p_cfg->name,
                    filter_id_std);
        }

        filter_id_ext = can_add_rx_filter(p_cfg,
                                          _can_rx_cb,
                                          (void *)&can_contexts[i],
                                          &ext_filter);
        if (filter_id_ext < 0)
        {
            LOG_ERR("Failed to add extended RX filter for %s (err %d)",
                    p_cfg->name,
                    filter_id_ext);
        }
        
        ret = can_start(p_cfg);
        if (ret != 0)
        {
            LOG_ERR("Failed to start CAN device %s (err %d)", p_cfg->name, ret);
            SERVER_CH_SET_NO_NOTIFY(can_state_channel[i], (bool)false);
            can_contexts[i].is_on = false;
            continue;
        }
        
        SERVER_CH_SET_NO_NOTIFY(can_state_channel[i], (bool)true);
        can_contexts[i].is_on = true;
        SERVER_CH_SET(can_status_channel[i], (uint32_t)CAN_ACTIVE);
          
        LOG_INF("CAN device %s successfully initialized and started", p_cfg->name);
    }

    SERVER_CH_SET_NO_NOTIFY(CAN1_BAUD_NOM,  can_contexts[0].nominal_baud);
    SERVER_CH_SET_NO_NOTIFY(CAN2_BAUD_NOM,  can_contexts[1].nominal_baud);
    SERVER_CH_SET_NO_NOTIFY(CAN3_BAUD_NOM,  can_contexts[2].nominal_baud);

    SERVER_CH_SET_NO_NOTIFY(CAN1_BAUD_DATA, can_contexts[0].data_baud);
    SERVER_CH_SET_NO_NOTIFY(CAN2_BAUD_DATA, can_contexts[1].data_baud);
    SERVER_CH_SET_NO_NOTIFY(CAN3_BAUD_DATA, can_contexts[2].data_baud);

    k_poll_event_init(&can_tx_poll_events[0],
                      K_POLL_TYPE_MSGQ_DATA_AVAILABLE, // Тип: появление данных в очереди
                      K_POLL_MODE_NOTIFY_ONLY,         // Режим: только уведомить
                      (void *)&can1_tx_msgq);
    k_poll_event_init(&can_tx_poll_events[1],
                      K_POLL_TYPE_MSGQ_DATA_AVAILABLE, // Тип: появление данных в очереди
                      K_POLL_MODE_NOTIFY_ONLY,         // Режим: только уведомить
                      (void *)&can2_tx_msgq);
    k_poll_event_init(&can_tx_poll_events[2],
                      K_POLL_TYPE_MSGQ_DATA_AVAILABLE, // Тип: появление данных в очереди
                      K_POLL_MODE_NOTIFY_ONLY,         // Режим: только уведомить
                      (void *)&can3_tx_msgq);

    k_work_poll_init(&can_task, _can_tx_hdlr);
    app_worker_poll_submit(&can_task,
                           can_tx_poll_events,
                           ARRAY_SIZE(can_tx_poll_events),
                           CAN_K_WORK);

    return init_res;
}

/***************************************************************************************************
 *                                        PUBLIC FUNCTIONS
 **************************************************************************************************/

// Регистрация инициализации модуля и серверных каналов обмена
SYS_INIT(_dev_can_init, CAN_DEAMON_INIT_LEVEL, CAN_DEAMON_INIT_PRIOR);

SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(CAN1_TX, &can1_tx_msgq, CAN_MSG_DATA);
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(CAN2_TX, &can2_tx_msgq, CAN_MSG_DATA);
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(CAN3_TX, &can3_tx_msgq, CAN_MSG_DATA);

SERVER_IN_CHANNEL_DEFINE(CAN1_RX, &can1_rx_chan, 0, CAN_MSG_DATA);
SERVER_IN_CHANNEL_DEFINE(CAN2_RX, &can2_rx_chan, 0, CAN_MSG_DATA);
SERVER_IN_CHANNEL_DEFINE(CAN3_RX, &can3_rx_chan, 0, CAN_MSG_DATA);

SERVER_SETTING_CHANNEL_DEFINE(CAN1_STATE,     &can_state_chan, 0, BOOL_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN2_STATE,     &can_state_chan, 1, BOOL_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN3_STATE,     &can_state_chan, 2, BOOL_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN1_LIST,      &can_state_chan, 3, BOOL_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN2_LIST,      &can_state_chan, 4, BOOL_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN3_LIST,      &can_state_chan, 5, BOOL_DATA);

SERVER_SETTING_CHANNEL_DEFINE(CAN1_BAUD_NOM,  &can_brate_chan, 0, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN2_BAUD_NOM,  &can_brate_chan, 1, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN3_BAUD_NOM,  &can_brate_chan, 2, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN1_BAUD_DATA, &can_brate_chan, 3, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN2_BAUD_DATA, &can_brate_chan, 4, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN3_BAUD_DATA, &can_brate_chan, 5, UINT_DATA);


SERVER_SETTING_CHANNEL_DEFINE(CAN1_STATUS,  &can_status_chan, 0, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN2_STATUS,  &can_status_chan, 1, UINT_DATA);
SERVER_SETTING_CHANNEL_DEFINE(CAN3_STATUS,  &can_status_chan, 2, UINT_DATA);


/***************************************************************************************************
 *                                           END OF FILE
 **************************************************************************************************/