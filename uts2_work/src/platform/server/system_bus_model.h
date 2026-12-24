#pragma once
#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/drivers/can.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/zbus/zbus.h>

#include "system_define.h"

/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/

#define SYS_BUS_DEFAULT_TMO     K_MSEC(10)

#define EEPROM_EVENT_CH         EVENT_1_REG
#define AD5243_ERROR_CH         HARDWARE_ERROR_REGISTER1
#define EEPROM_ERROR_CH         HARDWARE_ERROR_REGISTER1
#define I2C_SENS_ERROR_CH       HARDWARE_ERROR_REGISTER1

#if defined(CONFIG_CAN_FD_MODE)
    #define SYS_CAN_MAX_DLEN    64
#else
    #define SYS_CAN_MAX_DLEN    8
#endif

/***************************************************************************************************
 *                                           PUBLIC TYPES
 **************************************************************************************************/

typedef enum
{
    EEPORM_IU_ERROR   = 0x0001 << 0,
    EEPORM_CU_ERROR   = 0x0001 << 1,
    FRAM_MU_ERROR     = 0x0001 << 3,
    ADS1115_IU_ERROR  = 0x0001 << 4,
    AD5243_IU_ERROR   = 0x0001 << 5,
    TMP112_MU_ERROR   = 0x0001 << 6,
    TMP112_IU_ERROR   = 0x0001 << 7,
    BH1750_1_IU_ERROR = 0x0001 << 8,
    BH1750_2_IU_ERROR = 0x0001 << 9,
} hw_error_channel_1_t;

typedef enum
{
    EVENT_EEPROM_IU_WRITE_OK    = 0x0001 << 0,
    EVENT_EEPROM_IU_WRITE_ERROR = 0x0001 << 1,
    EVENT_EEPROM_IU_CRC_ERROR   = 0x0001 << 2,
    EVENT_EEPROM_CU_WRITE_OK    = 0x0001 << 3,
    EVENT_EEPROM_CU_WRITE_ERROR = 0x0001 << 4,
    EVENT_EEPROM_CU_CRC_ERROR   = 0x0001 << 5,

    ADS1115_IU_WARNNIG          = 0x0001 << 3,
    BRD_LOW_CUR_SEN_WARNING     = 0x0001 << 4,
} HARDWARE_WARNING_REGISTER1_t;

typedef enum
{
    LIN_PULL_DOWN_OFF = 0,
    LIN_PULL_DOWN_ON  = 1,
} lin_pull_down_state_t;

typedef enum
{
    STATE_IN    = 0,
    STATE_LOW   = 1,
    STATE_HIGH  = 2,
    STATE_SHORT = 3,
} LOW_CUR_OUT_STATE_t;

typedef enum
{
    SYS_BUS_TYPE_QUEUE = 0,
    SYS_BUS_TYPE_BOOL,
    SYS_BUS_TYPE_U8,
    SYS_BUS_TYPE_U16,
    SYS_BUS_TYPE_U32,
    SYS_BUS_TYPE_FLOAT,
    SYS_BUS_TYPE_CAN_MSG,

    /* Legacy-псевдонимы (полная обратная совместимость) */
    QUEUE_DATA   = SYS_BUS_TYPE_QUEUE,
    BOOL_DATA    = SYS_BUS_TYPE_BOOL,
    U8_DATA      = SYS_BUS_TYPE_U8,
    HWORD_DATA   = SYS_BUS_TYPE_U16,
    UINT_DATA    = SYS_BUS_TYPE_U32,
    FLOAT_DATA   = SYS_BUS_TYPE_FLOAT,
    CAN_MSG_DATA = SYS_BUS_TYPE_CAN_MSG,
} sys_bus_data_type_t;

typedef sys_bus_data_type_t SYSTEM_BUS_DATA_TYPE;

typedef enum
{
    CAN_UNKNOWN,
    CAN_ACTIVE,
    CAN_PASSIVE,
    CAN_WARNING,
    CAN_BUS_OFF,
    CAN_STOPPED,
} CAN_STATUS_t;

typedef struct
{
    uint32_t id;                       ///< CAN Identifier (Standard / Extended)
    uint8_t  dlc;                      ///< Реальная длина данных в байтах (0..64)
    uint8_t  flags;                    ///< Флаговая маска (CAN_FRAME_FDF, CAN_FRAME_IDE и т.д.)
    uint8_t  data[SYS_CAN_MAX_DLEN];   ///< Полезная нагрузка CAN
} system_can_message_t;

struct system_bus_handler
{
    SYSTEM_BUS_ID               bus_id;       ///< ID параметра
    const struct zbus_channel  *channel;      ///< Ссылка на канал Zbus
    sys_bus_data_type_t         channel_type; ///< Тип данных элемента
    uint32_t                    system_index; ///< Индекс элемента в структуре канала
    const struct k_msgq        *queue;        ///< Прямая очередь (для QUEUE_ONLY)
};

typedef union server_data
{
    bool     sd_bool;
    uint8_t  sd_u8;
    uint16_t sd_u16;
    uint32_t sd_uint;
    float    sd_float;
} server_data_t;

typedef struct server_request
{
    server_data_t  value;
    SYSTEM_BUS_ID  id;
    struct k_sem  *sync;
    uint8_t       *response;
} server_request;

/***************************************************************************************************
 *                              МАКРОСЫ РЕГИСТРАЦИИ КАНАЛОВ (ROM)
 **************************************************************************************************/

#define SYS_BUS_CHAN_DEFINE(_id, _chan_ptr, _index, _chan_type)                                    \
    const struct system_bus_handler __attribute__((section("param_routes"), used)) route_##_id = { \
        .bus_id       = (_id),                                                                     \
        .channel      = (_chan_ptr),                                                               \
        .channel_type = (_chan_type),                                                              \
        .system_index = (_index),                                                                  \
        .queue        = NULL,                                                                      \
    }

#define SYS_BUS_QUEUE_CHAN_DEFINE(_id, _queue_ptr, _chan_type)                                     \
    const struct system_bus_handler __attribute__((section("param_routes"), used)) route_##_id = { \
        .bus_id       = (_id),                                                                     \
        .channel      = NULL,                                                                      \
        .channel_type = (_chan_type),                                                              \
        .system_index = 0,                                                                         \
        .queue        = (_queue_ptr),                                                              \
    }

/* Legacy-макросы регистрации (полная совместимость) */
#define SERVER_CHANNEL_DEFINE(id, chan_ptr, index, chan_type) \
    SYS_BUS_CHAN_DEFINE(id, chan_ptr, index, chan_type)
#define SERVER_IN_CHANNEL_DEFINE(id, chan_ptr, index, chan_type) \
    SYS_BUS_CHAN_DEFINE(id, chan_ptr, index, chan_type)
#define SERVER_SETTING_CHANNEL_DEFINE(id, chan_ptr, index, chan_type) \
    SYS_BUS_CHAN_DEFINE(id, chan_ptr, index, chan_type)
#define SERVER_OUT_CHANNEL_DEFINE(id, chan_ptr, index, chan_type) \
    SYS_BUS_CHAN_DEFINE(id, chan_ptr, index, chan_type)
#define SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(id, chan_ptr, chan_type) \
    SYS_BUS_QUEUE_CHAN_DEFINE(id, chan_ptr, chan_type)

/***************************************************************************************************
 *                            НОВЫЙ API: ОБЫЧНЫЕ ВЫЗОВЫ (ИЗ ПОТОКОВ)
 **************************************************************************************************/

/* --- Скалярное чтение (zbus_chan_claim -> copy -> finish) --- */
int sys_bus_get_bool(SYSTEM_BUS_ID _id, bool *_p_val);
int sys_bus_get_u8(SYSTEM_BUS_ID _id, uint8_t *_p_val);
int sys_bus_get_u16(SYSTEM_BUS_ID _id, uint16_t *_p_val);
int sys_bus_get_u32(SYSTEM_BUS_ID _id, uint32_t *_p_val);
int sys_bus_get_float(SYSTEM_BUS_ID _id, float *_p_val);

/* --- Скалярная запись (zbus_chan_claim -> copy -> finish -> optional notify) --- */
int sys_bus_set_bool(SYSTEM_BUS_ID _id, bool _val, bool _notify);
int sys_bus_set_u8(SYSTEM_BUS_ID _id, uint8_t _val, bool _notify);
int sys_bus_set_u16(SYSTEM_BUS_ID _id, uint16_t _val, bool _notify);
int sys_bus_set_u32(SYSTEM_BUS_ID _id, uint32_t _val, bool _notify);
int sys_bus_set_float(SYSTEM_BUS_ID _id, float _val, bool _notify);

/* --- Запросы серверу (через k_msgq в channel->user_data, async/sync) --- */
int sys_bus_req_bool(SYSTEM_BUS_ID _id, bool _val, struct k_sem *_p_sync, uint8_t *_p_ret, k_timeout_t _tmo);
int sys_bus_req_u8(SYSTEM_BUS_ID _id, uint8_t _val, struct k_sem *_p_sync, uint8_t *_p_ret, k_timeout_t _tmo);
int sys_bus_req_u16(SYSTEM_BUS_ID _id, uint16_t _val, struct k_sem *_p_sync, uint8_t *_p_ret, k_timeout_t _tmo);
int sys_bus_req_u32(SYSTEM_BUS_ID _id, uint32_t _val, struct k_sem *_p_sync, uint8_t *_p_ret, k_timeout_t _tmo);
int sys_bus_req_float(SYSTEM_BUS_ID _id, float _val, struct k_sem *_p_sync, uint8_t *_p_ret, k_timeout_t _tmo);

/* --- Битовые операции над U32-каналами (атомарно под одним claim) --- */
int sys_bus_bit_set(SYSTEM_BUS_ID _id, uint8_t _bit_idx);
int sys_bus_bit_clear(SYSTEM_BUS_ID _id, uint8_t _bit_idx);
int sys_bus_bit_set_if_needed(SYSTEM_BUS_ID _id, uint8_t _bit_idx);
int sys_bus_bit_clear_if_needed(SYSTEM_BUS_ID _id, uint8_t _bit_idx);
int sys_bus_bit_get(SYSTEM_BUS_ID _id, uint8_t _bit_idx, bool *_p_val);
int sys_bus_mask_set(SYSTEM_BUS_ID _id, uint32_t _mask);
int sys_bus_mask_clear(SYSTEM_BUS_ID _id, uint32_t _mask);

/* --- Прямые очереди (QUEUE_ONLY) и сообщения (CAN / UART) --- */
int sys_bus_queue_push_bool(SYSTEM_BUS_ID _id, const bool *_p_val, k_timeout_t _tmo);
int sys_bus_queue_push_u8(SYSTEM_BUS_ID _id, const uint8_t *_p_val, k_timeout_t _tmo);
int sys_bus_queue_push_char(SYSTEM_BUS_ID _id, const char *_p_val, k_timeout_t _tmo);
int sys_bus_queue_push_u16(SYSTEM_BUS_ID _id, const uint16_t *_p_val, k_timeout_t _tmo);
int sys_bus_queue_push_u32(SYSTEM_BUS_ID _id, const uint32_t *_p_val, k_timeout_t _tmo);
int sys_bus_queue_push_float(SYSTEM_BUS_ID _id, const float *_p_val, k_timeout_t _tmo);
int sys_bus_queue_push_can(SYSTEM_BUS_ID _id, const system_can_message_t *_p_val, k_timeout_t _tmo);

int sys_bus_get_can(SYSTEM_BUS_ID _id, system_can_message_t *_p_val);
int sys_bus_get_uart_msg(SYSTEM_BUS_ID _id, uint8_t *_p_val);
int sys_bus_get_u16_msg(SYSTEM_BUS_ID _id, uint16_t *_p_val);

/* --- Подписка слушателя в рантайме (CONFIG_ZBUS_RUNTIME_OBSERVERS=y) --- */
int sys_bus_listener_attach(const struct zbus_observer *_p_listener, SYSTEM_BUS_ID _id);

/***************************************************************************************************
 *             НОВЫЙ API: ВЫЗОВЫ ИЗ СЛУШАТЕЛЕЙ ZBUS (*_from_listener, БЕЗ CLAIM/NOTIFY)
 *  Используйте ТОЛЬКО для канала, который уже заблокирован (передан в callback слушателя),
 *  а также для неблокирующей отправки (K_NO_WAIT) в очереди / ISR.
 **************************************************************************************************/

/* --- Скалярное чтение (через zbus_chan_const_msg) --- */
int sys_bus_get_bool_from_listener(SYSTEM_BUS_ID _id, bool *_p_val);
int sys_bus_get_u8_from_listener(SYSTEM_BUS_ID _id, uint8_t *_p_val);
int sys_bus_get_u16_from_listener(SYSTEM_BUS_ID _id, uint16_t *_p_val);
int sys_bus_get_u32_from_listener(SYSTEM_BUS_ID _id, uint32_t *_p_val);
int sys_bus_get_float_from_listener(SYSTEM_BUS_ID _id, float *_p_val);

/* --- Скалярная запись (через zbus_chan_msg, без notify во избежание рекурсии) --- */
int sys_bus_set_bool_from_listener(SYSTEM_BUS_ID _id, bool _val);
int sys_bus_set_u8_from_listener(SYSTEM_BUS_ID _id, uint8_t _val);
int sys_bus_set_u16_from_listener(SYSTEM_BUS_ID _id, uint16_t _val);
int sys_bus_set_u32_from_listener(SYSTEM_BUS_ID _id, uint32_t _val);
int sys_bus_set_float_from_listener(SYSTEM_BUS_ID _id, float _val);

/* --- Битовые операции без claim/notify --- */
int sys_bus_bit_set_from_listener(SYSTEM_BUS_ID _id, uint8_t _bit_idx);
int sys_bus_bit_clear_from_listener(SYSTEM_BUS_ID _id, uint8_t _bit_idx);
int sys_bus_bit_get_from_listener(SYSTEM_BUS_ID _id, uint8_t _bit_idx, bool *_p_val);
int sys_bus_mask_set_from_listener(SYSTEM_BUS_ID _id, uint32_t _mask);
int sys_bus_mask_clear_from_listener(SYSTEM_BUS_ID _id, uint32_t _mask);

/* --- Сообщения CAN / UART без claim --- */
int sys_bus_get_can_from_listener(SYSTEM_BUS_ID _id, system_can_message_t *_p_val);
int sys_bus_get_uart_msg_from_listener(SYSTEM_BUS_ID _id, uint8_t *_p_val);
int sys_bus_get_u16_msg_from_listener(SYSTEM_BUS_ID _id, uint16_t *_p_val);

/***************************************************************************************************
 *                                       НОВЫЕ МАКРОСЫ (C11 _Generic)
 **************************************************************************************************/

#define SYS_BUS_GET(_id, _p_val) _Generic(*(_p_val), \
    bool:     sys_bus_get_bool,                      \
    uint8_t:  sys_bus_get_u8,                        \
    uint16_t: sys_bus_get_u16,                       \
    uint32_t: sys_bus_get_u32,                       \
    float:    sys_bus_get_float                      \
)((_id), (_p_val))

#define SYS_BUS_GET_FROM_LISTENER(_id, _p_val) _Generic(*(_p_val), \
    bool:     sys_bus_get_bool_from_listener,                      \
    uint8_t:  sys_bus_get_u8_from_listener,                        \
    uint16_t: sys_bus_get_u16_from_listener,                       \
    uint32_t: sys_bus_get_u32_from_listener,                       \
    float:    sys_bus_get_float_from_listener                      \
)((_id), (_p_val))

#define SYS_BUS_SET(_id, _val) _Generic((_val), \
    bool:     sys_bus_set_bool,                 \
    uint8_t:  sys_bus_set_u8,                   \
    uint16_t: sys_bus_set_u16,                  \
    uint32_t: sys_bus_set_u32,                  \
    int:      sys_bus_set_u32,                  \
    float:    sys_bus_set_float                 \
)((_id), (_val), true)

#define SYS_BUS_SET_NO_NOTIFY(_id, _val) _Generic((_val), \
    bool:     sys_bus_set_bool,                           \
    uint8_t:  sys_bus_set_u8,                             \
    uint16_t: sys_bus_set_u16,                            \
    uint32_t: sys_bus_set_u32,                            \
    int:      sys_bus_set_u32,                            \
    float:    sys_bus_set_float                           \
)((_id), (_val), false)

#define SYS_BUS_SET_FROM_LISTENER(_id, _val) _Generic((_val), \
    bool:     sys_bus_set_bool_from_listener,                 \
    uint8_t:  sys_bus_set_u8_from_listener,                   \
    uint16_t: sys_bus_set_u16_from_listener,                  \
    uint32_t: sys_bus_set_u32_from_listener,                  \
    int:      sys_bus_set_u32_from_listener,                  \
    float:    sys_bus_set_float_from_listener                 \
)((_id), (_val))

#define SYS_BUS_REQ_ASYNC(_id, _val) _Generic((_val), \
    bool:     sys_bus_req_bool,                       \
    uint8_t:  sys_bus_req_u8,                         \
    uint16_t: sys_bus_req_u16,                        \
    uint32_t: sys_bus_req_u32,                        \
    int:      sys_bus_req_u32,                        \
    float:    sys_bus_req_float                       \
)((_id), (_val), NULL, NULL, SYS_BUS_DEFAULT_TMO)

#define SYS_BUS_REQ_ASYNC_FROM_LISTENER(_id, _val) _Generic((_val), \
    bool:     sys_bus_req_bool,                                     \
    uint8_t:  sys_bus_req_u8,                                       \
    uint16_t: sys_bus_req_u16,                                      \
    uint32_t: sys_bus_req_u32,                                      \
    int:      sys_bus_req_u32,                                      \
    float:    sys_bus_req_float                                     \
)((_id), (_val), NULL, NULL, K_NO_WAIT)

#define SYS_BUS_REQ_SYNC(_id, _val, _sync, _ret) _Generic((_val), \
    bool:     sys_bus_req_bool,                                   \
    uint8_t:  sys_bus_req_u8,                                     \
    uint16_t: sys_bus_req_u16,                                    \
    uint32_t: sys_bus_req_u32,                                    \
    int:      sys_bus_req_u32,                                    \
    float:    sys_bus_req_float                                   \
)((_id), (_val), (_sync), (_ret), SYS_BUS_DEFAULT_TMO)

#define SYS_BUS_QUEUE_PUSH(_id, _p_val) _Generic(*(_p_val), \
    system_can_message_t: sys_bus_queue_push_can,           \
    bool:                 sys_bus_queue_push_bool,          \
    uint8_t:              sys_bus_queue_push_u8,            \
    char:                 sys_bus_queue_push_char,          \
    uint16_t:             sys_bus_queue_push_u16,           \
    uint32_t:             sys_bus_queue_push_u32,           \
    float:                sys_bus_queue_push_float          \
)((_id), (_p_val), SYS_BUS_DEFAULT_TMO)

#define SYS_BUS_QUEUE_PUSH_FROM_LISTENER(_id, _p_val) _Generic(*(_p_val), \
    system_can_message_t: sys_bus_queue_push_can,                         \
    bool:                 sys_bus_queue_push_bool,                        \
    uint8_t:              sys_bus_queue_push_u8,                          \
    char:                 sys_bus_queue_push_char,                        \
    uint16_t:             sys_bus_queue_push_u16,                         \
    uint32_t:             sys_bus_queue_push_u32,                         \
    float:                sys_bus_queue_push_float                        \
)((_id), (_p_val), K_NO_WAIT)

#define SYS_BUS_GET_MSG(_id, _p_val) _Generic(*(_p_val), \
    system_can_message_t: sys_bus_get_can,               \
    uint8_t:              sys_bus_get_uart_msg,          \
    char:                 sys_bus_get_uart_msg,          \
    uint16_t:             sys_bus_get_u16_msg            \
)((_id), (_p_val))

#define SYS_BUS_GET_MSG_FROM_LISTENER(_id, _p_val) _Generic(*(_p_val), \
    system_can_message_t: sys_bus_get_can_from_listener,               \
    uint8_t:              sys_bus_get_uart_msg_from_listener,          \
    char:                 sys_bus_get_uart_msg_from_listener,          \
    uint16_t:             sys_bus_get_u16_msg_from_listener            \
)((_id), (_p_val))

#define SYS_BUS_BIT_SET(_id, _bit)                    sys_bus_bit_set((_id), (_bit))
#define SYS_BUS_BIT_CLEAR(_id, _bit)                  sys_bus_bit_clear((_id), (_bit))
#define SYS_BUS_BIT_SET_IF_NEEDED(_id, _bit)          sys_bus_bit_set_if_needed((_id), (_bit))
#define SYS_BUS_BIT_CLEAR_IF_NEEDED(_id, _bit)        sys_bus_bit_clear_if_needed((_id), (_bit))
#define SYS_BUS_BIT_GET(_id, _bit, _p_val)            sys_bus_bit_get((_id), (_bit), (_p_val))
#define SYS_BUS_MASK_SET(_id, _mask)                  sys_bus_mask_set((_id), (_mask))
#define SYS_BUS_MASK_CLEAR(_id, _mask)                sys_bus_mask_clear((_id), (_mask))

#define SYS_BUS_BIT_SET_FROM_LISTENER(_id, _bit)      sys_bus_bit_set_from_listener((_id), (_bit))
#define SYS_BUS_BIT_CLEAR_FROM_LISTENER(_id, _bit)    sys_bus_bit_clear_from_listener((_id), (_bit))
#define SYS_BUS_BIT_GET_FROM_LISTENER(_id, _bit, _pv) sys_bus_bit_get_from_listener((_id), (_bit), (_pv))
#define SYS_BUS_MASK_SET_FROM_LISTENER(_id, _mask)    sys_bus_mask_set_from_listener((_id), (_mask))
#define SYS_BUS_MASK_CLEAR_FROM_LISTENER(_id, _mask)  sys_bus_mask_clear_from_listener((_id), (_mask))

/***************************************************************************************************
 *                    LEGACY API (ОСТАВЛЕН ДЛЯ ПОСТЕПЕННОЙ МИГРАЦИИ КОДА)
 **************************************************************************************************/

int serever_set_bool(SYSTEM_BUS_ID id, bool _val, struct k_sem *sync, uint8_t *ret);
int serever_set_u32(SYSTEM_BUS_ID id, uint32_t _val, struct k_sem *sync, uint8_t *ret);
int serever_set_real(SYSTEM_BUS_ID id, float _val, struct k_sem *sync, uint8_t *ret);

int bus_set_float(SYSTEM_BUS_ID id, float _val, bool notifycation);
int bus_set_u32(SYSTEM_BUS_ID id, uint32_t _val, bool notifycation);
int bus_set_u16(SYSTEM_BUS_ID id, uint16_t _val, bool notifycation);
int bus_set_u8(SYSTEM_BUS_ID id, uint8_t _val, bool notifycation);
int bus_set_bool(SYSTEM_BUS_ID id, bool _val, bool notifycation);

int bus_get_bool(SYSTEM_BUS_ID id, bool *_val);
int bus_get_u8(SYSTEM_BUS_ID id, uint8_t *_val);
int bus_get_u16(SYSTEM_BUS_ID id, uint16_t *_val);
int bus_get_u32(SYSTEM_BUS_ID id, uint32_t *_val);
int bus_get_real(SYSTEM_BUS_ID id, float *_val);
int server_get_real_fast(SYSTEM_BUS_ID id, float *_val);

int bus_set_bit(SYSTEM_BUS_ID id, uint8_t bit_index);
int bus_clear_bit(SYSTEM_BUS_ID id, uint8_t bit_index);
int bus_set_bit_if_needed(SYSTEM_BUS_ID id, uint8_t bit_index);
int bus_clear_bit_if_needed(SYSTEM_BUS_ID id, uint8_t bit_index);
int bus_get_bit(SYSTEM_BUS_ID id, uint8_t bit_index, bool *bit_val);
int bus_set_mask(SYSTEM_BUS_ID id, uint32_t mask);
int bus_clear_mask(SYSTEM_BUS_ID id, uint32_t mask);

int bus_set_can(SYSTEM_BUS_ID id, system_can_message_t *_val);
int bus_get_can(SYSTEM_BUS_ID id, system_can_message_t *_val);
int bus_set_uart(SYSTEM_BUS_ID id, const uint8_t *_val);
int bus_get_uart(SYSTEM_BUS_ID id, uint8_t *_val);

int bus_listener_attach(const struct zbus_observer *listener, SYSTEM_BUS_ID id);

#define SERVER_CH_SET_ASYC(id, val)             SYS_BUS_REQ_ASYNC((id), (val))
#define SERVER_CH_SET_SYC(id, val, sync, ret)   SYS_BUS_REQ_SYNC((id), (val), (sync), (ret))
#define SERVER_CH_SET(id, val)                  SYS_BUS_SET((id), (val))
#define SERVER_CH_SET_NO_NOTIFY(id, val)        SYS_BUS_SET_NO_NOTIFY((id), (val))
#define SYSTEM_BUS_GET(id, val)                 SYS_BUS_GET((id), (val))
#define SERVER_CH_GET(id, val)                  SYS_BUS_GET((id), (val))

#define SERVER_CH_SET_BIT(id, mask)             SYS_BUS_BIT_SET((id), (mask))
#define SERVER_CH_CLEAR_BIT(id, mask)           SYS_BUS_BIT_CLEAR((id), (mask))
#define SERVER_CH_SET_BIT_IF_NEEDED(id, mask)   SYS_BUS_BIT_SET_IF_NEEDED((id), (mask))
#define SERVER_CH_CLEAR_BIT_IF_NEEDED(id, mask) SYS_BUS_BIT_CLEAR_IF_NEEDED((id), (mask))
#define SERVER_CH_GET_BIT(id, mask, val)        SYS_BUS_BIT_GET((id), (mask), (val))
#define SERVER_CH_SET_MASK(id, mask)            SYS_BUS_MASK_SET((id), (mask))
#define SERVER_CH_CLEAR_MASK(id, mask)          SYS_BUS_MASK_CLEAR((id), (mask))

static inline int sys_bus_queue_push_char_legacy(SYSTEM_BUS_ID id, const char *val)
{
    return sys_bus_queue_push_char(id, val, SYS_BUS_DEFAULT_TMO);
}

static inline int sys_bus_queue_push_u16_legacy(SYSTEM_BUS_ID id, const uint16_t *val)
{
    return sys_bus_queue_push_u16(id, val, SYS_BUS_DEFAULT_TMO);
}

static inline int bus_get_uart_char_legacy(SYSTEM_BUS_ID id, char *val)
{
    return sys_bus_get_uart_msg_from_listener(id, (uint8_t *)val);
}

#define SYSTEM_BUS_SET_P(id, val) _Generic(*(val), \
    system_can_message_t: bus_set_can,             \
    uint8_t:              bus_set_uart,            \
    char:                 sys_bus_queue_push_char_legacy, \
    uint16_t:             sys_bus_queue_push_u16_legacy   \
)((id), (val))

#define SYSTEM_BUS_GET_P(id, val) _Generic(*(val), \
    system_can_message_t: bus_get_can,             \
    uint8_t:              bus_get_uart,            \
    char:                 bus_get_uart_char_legacy,\
    uint16_t:             sys_bus_get_u16_msg_from_listener \
)((id), (val))

/***************************************************************************************************
 *                              УТИЛИТЫ УПАКОВКИ КОНФИГУРАЦИИ UART
 **************************************************************************************************/

static inline uint32_t uart_detect_pack_cfg(uint32_t baudrate,
                                            enum uart_config_parity parity,
                                            enum uart_config_stop_bits stop,
                                            enum uart_config_data_bits data)
{
    return (baudrate & 0x00FFFFFFU) |
           (((uint32_t)parity & 0x07U) << 24) |
           (((uint32_t)stop & 0x03U) << 27) |
           (((uint32_t)data & 0x07U) << 29);
}

static inline uint32_t uart_detect_unpack_baud(uint32_t cfg)
{
    return cfg & 0x00FFFFFFU;
}

static inline enum uart_config_parity uart_detect_unpack_parity(uint32_t cfg)
{
    return (enum uart_config_parity)((cfg >> 24) & 0x07U);
}

static inline enum uart_config_stop_bits uart_detect_unpack_stop(uint32_t cfg)
{
    return (enum uart_config_stop_bits)((cfg >> 27) & 0x03U);
}

static inline enum uart_config_data_bits uart_detect_unpack_data(uint32_t cfg)
{
    return (enum uart_config_data_bits)((cfg >> 29) & 0x07U);
}

#ifdef __cplusplus
}
#endif