/**
 *  @file       system_bus_model.c
 *  @headerfile system_bus_model.h
 *
 *  @brief      Оптимизированная реализация системной шины параметров поверх Zbus и k_msgq
 *  @details    Поддерживает типы bool, uint8_t, uint16_t, uint32_t, float, а также CAN/UART.
 *              Разделяет потоковые вызовы (с zbus_chan_claim) и вызовы из слушателей Zbus
 *              (*_from_listener — без claim/finish/notify). Сохранена обратная совместимость.
 */

/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/
#include "system_bus_model.h"
#include "system_define.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/iterable_sections.h>

/***************************************************************************************************
 *                                          PRIVATE DATA
 **************************************************************************************************/

extern const struct system_bus_handler __start_param_routes[];
extern const struct system_bus_handler __stop_param_routes[];

/* RAM-кэш указателей на дескрипторы в ROM */
static const struct system_bus_handler *cache[SYSTEM_BUS_COUNT];

/***************************************************************************************************
 *                                     INTERNAL CORE HELPERS
 **************************************************************************************************/

static int system_bus_cache_init(void)
{
    for (const struct system_bus_handler *p_handler = __start_param_routes;
         p_handler < __stop_param_routes;
         p_handler++)
    {
        if (p_handler->bus_id < SYSTEM_BUS_COUNT)
        {
            cache[p_handler->bus_id] = p_handler;
        }
    }
    return 0;
}

SYS_INIT(system_bus_cache_init, SERVER_INIT_LEVEL, SERVER_INIT_PRIOR);

static inline const struct system_bus_handler *_get_handler(SYSTEM_BUS_ID _id)
{
    if (_id >= SYSTEM_BUS_COUNT)
    {
        return NULL;
    }
    return cache[_id];
}

static inline bool _check_bounds(const struct zbus_channel *const _p_chan,
                                 const uint32_t                   _index,
                                 const size_t                     _elem_size)
{
    return (_index < (zbus_chan_msg_size(_p_chan) / _elem_size));
}

static int _sys_bus_get_raw(SYSTEM_BUS_ID       _id,
                            sys_bus_data_type_t _expected_type,
                            size_t              _elem_size,
                            void               *_p_out,
                            bool                _from_listener,
                            k_timeout_t         _tmo)
{
    const struct system_bus_handler *p_handler = _get_handler(_id);
    const void                      *p_raw_msg = NULL;
    int                              ret       = 0;

    if (_p_out == NULL)
    {
        return -EINVAL;
    }

    if ((p_handler == NULL)
        || (p_handler->channel == NULL)
        || (p_handler->channel_type != _expected_type)
       )
    {
        return -ENODEV;
    }

    if (!_check_bounds(p_handler->channel, p_handler->system_index, _elem_size))
    {
        return -ERANGE;
    }

    if (!_from_listener)
    {
        ret = zbus_chan_claim(p_handler->channel, _tmo);
        if (ret != 0)
        {
            return ret;
        }
    }

    p_raw_msg = zbus_chan_const_msg(p_handler->channel);
    if (p_raw_msg != NULL)
    {
        memcpy(_p_out,
               (const uint8_t *)p_raw_msg + ((size_t)p_handler->system_index * _elem_size),
               _elem_size);
    }
    else
    {
        ret = -ENODEV;
    }

    if (!_from_listener)
    {
        (void)zbus_chan_finish(p_handler->channel);
    }

    return ret;
}

static int _sys_bus_set_raw(SYSTEM_BUS_ID       _id,
                            sys_bus_data_type_t _expected_type,
                            size_t              _elem_size,
                            const void         *_p_in,
                            bool                _notify,
                            bool                _from_listener)
{
    const struct system_bus_handler *p_handler = _get_handler(_id);
    void                            *p_raw_msg = NULL;
    int                              ret       = 0;

    if (_p_in == NULL)
    {
        return -EINVAL;
    }

    if ((p_handler == NULL)
        || (p_handler->channel == NULL)
        || (p_handler->channel_type != _expected_type)
       )
    {
        return -ENODEV;
    }

    if (!_check_bounds(p_handler->channel, p_handler->system_index, _elem_size))
    {
        return -ERANGE;
    }

    if (!_from_listener)
    {
        ret = zbus_chan_claim(p_handler->channel, SYS_BUS_DEFAULT_TMO);
        if (ret != 0)
        {
            return ret;
        }
    }

    p_raw_msg = zbus_chan_msg(p_handler->channel);
    if (p_raw_msg != NULL)
    {
        memcpy((uint8_t *)p_raw_msg + ((size_t)p_handler->system_index * _elem_size),
               _p_in,
               _elem_size);
    }
    else
    {
        ret = -ENODEV;
    }

    if (!_from_listener)
    {
        (void)zbus_chan_finish(p_handler->channel);
        if ((ret == 0) && _notify)
        {
            ret = zbus_chan_notify(p_handler->channel, K_NO_WAIT);
        }
    }

    return ret;
}

static int _sys_bus_modify_bits_u32(SYSTEM_BUS_ID _id,
                                    uint32_t      _set_mask,
                                    uint32_t      _clear_mask,
                                    bool          _only_if_changed,
                                    bool          _from_listener)
{
    const struct system_bus_handler *p_handler = _get_handler(_id);
    void                            *p_raw_msg = NULL;
    uint8_t                         *p_slot    = NULL;
    uint32_t                         old_val   = 0;
    uint32_t                         new_val   = 0;
    bool                             changed   = false;
    int                              ret       = 0;

    if ((p_handler == NULL)
        || (p_handler->channel == NULL)
        || (p_handler->channel_type != SYS_BUS_TYPE_U32)
       )
    {
        return -ENODEV;
    }

    if (!_check_bounds(p_handler->channel, p_handler->system_index, sizeof(uint32_t)))
    {
        return -ERANGE;
    }

    if (!_from_listener)
    {
        ret = zbus_chan_claim(p_handler->channel, SYS_BUS_DEFAULT_TMO);
        if (ret != 0)
        {
            return ret;
        }
    }

    p_raw_msg = zbus_chan_msg(p_handler->channel);
    if (p_raw_msg != NULL)
    {
        p_slot = (uint8_t *)p_raw_msg + ((size_t)p_handler->system_index * sizeof(uint32_t));
        memcpy(&old_val, p_slot, sizeof(old_val));
        new_val = (old_val | _set_mask) & ~_clear_mask;
        changed = (new_val != old_val);

        if (changed)
        {
            memcpy(p_slot, &new_val, sizeof(new_val));
        }
    }
    else
    {
        ret = -ENODEV;
    }

    if (!_from_listener)
    {
        (void)zbus_chan_finish(p_handler->channel);
        if ((ret == 0) && (changed || !_only_if_changed))
        {
            ret = zbus_chan_notify(p_handler->channel, K_NO_WAIT);
        }
    }

    return ret;
}

static int _sys_bus_req_raw(SYSTEM_BUS_ID       _id,
                            sys_bus_data_type_t _expected_type,
                            server_data_t       _val,
                            struct k_sem       *_p_sync,
                            uint8_t            *_p_ret,
                            k_timeout_t         _tmo)
{
    const struct system_bus_handler *p_handler = _get_handler(_id);
    struct k_msgq                   *p_queue   = NULL;

    if ((p_handler == NULL)
        || (p_handler->channel == NULL)
        || (p_handler->channel_type != _expected_type)
       )
    {
        return -ENODEV;
    }

    p_queue = (struct k_msgq *)p_handler->channel->user_data;
    if (p_queue == NULL)
    {
        return -ENODEV;
    }

    struct server_request req = {
        .value    = _val,
        .id       = _id,
        .sync     = _p_sync,
        .response = _p_ret,
    };

    return k_msgq_put(p_queue, &req, _tmo);
}

static int _sys_bus_queue_put_raw(SYSTEM_BUS_ID _id,
                                  const void   *_p_val,
                                  size_t        _elem_size,
                                  k_timeout_t   _tmo)
{
    const struct system_bus_handler *p_handler = _get_handler(_id);
    struct k_msgq                   *p_queue   = NULL;

    if (_p_val == NULL)
    {
        return -EINVAL;
    }

    if ((p_handler == NULL) || (p_handler->queue == NULL))
    {
        return -ENODEV;
    }

    p_queue = (struct k_msgq *)p_handler->queue;
    if (p_queue->msg_size != _elem_size)
    {
        return -EMSGSIZE;
    }

    return k_msgq_put(p_queue, _p_val, _tmo);
}

static int _sys_bus_get_msg_raw(SYSTEM_BUS_ID _id,
                                void         *_p_out,
                                size_t        _elem_size,
                                bool          _from_listener)
{
    const struct system_bus_handler *p_handler = _get_handler(_id);
    const void                      *p_raw_msg = NULL;
    int                              ret       = 0;

    if (_p_out == NULL)
    {
        return -EINVAL;
    }

    if ((p_handler == NULL) || (p_handler->channel == NULL))
    {
        return -ENODEV;
    }

    if (zbus_chan_msg_size(p_handler->channel) < _elem_size)
    {
        return -ERANGE;
    }

    if (!_from_listener)
    {
        ret = zbus_chan_claim(p_handler->channel, SYS_BUS_DEFAULT_TMO);
        if (ret != 0)
        {
            return ret;
        }
    }

    p_raw_msg = zbus_chan_const_msg(p_handler->channel);
    if (p_raw_msg != NULL)
    {
        memcpy(_p_out, p_raw_msg, _elem_size);
    }
    else
    {
        ret = -ENODEV;
    }

    if (!_from_listener)
    {
        (void)zbus_chan_finish(p_handler->channel);
    }

    return ret;
}

/***************************************************************************************************
 *                              НОВЫЙ API: СКАЛЯРНЫЕ GET / SET
 **************************************************************************************************/

/* --- bool --- */
int sys_bus_get_bool(SYSTEM_BUS_ID _id, bool *_p_val)
{
    return _sys_bus_get_raw(_id, SYS_BUS_TYPE_BOOL, sizeof(bool), _p_val, false, SYS_BUS_DEFAULT_TMO);
}
int sys_bus_get_bool_from_listener(SYSTEM_BUS_ID _id, bool *_p_val)
{
    return _sys_bus_get_raw(_id, SYS_BUS_TYPE_BOOL, sizeof(bool), _p_val, true, K_NO_WAIT);
}
int sys_bus_set_bool(SYSTEM_BUS_ID _id, bool _val, bool _notify)
{
    return _sys_bus_set_raw(_id, SYS_BUS_TYPE_BOOL, sizeof(bool), &_val, _notify, false);
}
int sys_bus_set_bool_from_listener(SYSTEM_BUS_ID _id, bool _val)
{
    return _sys_bus_set_raw(_id, SYS_BUS_TYPE_BOOL, sizeof(bool), &_val, false, true);
}

/* --- uint8_t --- */
int sys_bus_get_u8(SYSTEM_BUS_ID _id, uint8_t *_p_val)
{
    return _sys_bus_get_raw(_id, SYS_BUS_TYPE_U8, sizeof(uint8_t), _p_val, false, SYS_BUS_DEFAULT_TMO);
}
int sys_bus_get_u8_from_listener(SYSTEM_BUS_ID _id, uint8_t *_p_val)
{
    return _sys_bus_get_raw(_id, SYS_BUS_TYPE_U8, sizeof(uint8_t), _p_val, true, K_NO_WAIT);
}
int sys_bus_set_u8(SYSTEM_BUS_ID _id, uint8_t _val, bool _notify)
{
    return _sys_bus_set_raw(_id, SYS_BUS_TYPE_U8, sizeof(uint8_t), &_val, _notify, false);
}
int sys_bus_set_u8_from_listener(SYSTEM_BUS_ID _id, uint8_t _val)
{
    return _sys_bus_set_raw(_id, SYS_BUS_TYPE_U8, sizeof(uint8_t), &_val, false, true);
}

/* --- uint16_t --- */
int sys_bus_get_u16(SYSTEM_BUS_ID _id, uint16_t *_p_val)
{
    return _sys_bus_get_raw(_id, SYS_BUS_TYPE_U16, sizeof(uint16_t), _p_val, false, SYS_BUS_DEFAULT_TMO);
}
int sys_bus_get_u16_from_listener(SYSTEM_BUS_ID _id, uint16_t *_p_val)
{
    return _sys_bus_get_raw(_id, SYS_BUS_TYPE_U16, sizeof(uint16_t), _p_val, true, K_NO_WAIT);
}
int sys_bus_set_u16(SYSTEM_BUS_ID _id, uint16_t _val, bool _notify)
{
    return _sys_bus_set_raw(_id, SYS_BUS_TYPE_U16, sizeof(uint16_t), &_val, _notify, false);
}
int sys_bus_set_u16_from_listener(SYSTEM_BUS_ID _id, uint16_t _val)
{
    return _sys_bus_set_raw(_id, SYS_BUS_TYPE_U16, sizeof(uint16_t), &_val, false, true);
}

/* --- uint32_t --- */
int sys_bus_get_u32(SYSTEM_BUS_ID _id, uint32_t *_p_val)
{
    return _sys_bus_get_raw(_id, SYS_BUS_TYPE_U32, sizeof(uint32_t), _p_val, false, SYS_BUS_DEFAULT_TMO);
}
int sys_bus_get_u32_from_listener(SYSTEM_BUS_ID _id, uint32_t *_p_val)
{
    return _sys_bus_get_raw(_id, SYS_BUS_TYPE_U32, sizeof(uint32_t), _p_val, true, K_NO_WAIT);
}
int sys_bus_set_u32(SYSTEM_BUS_ID _id, uint32_t _val, bool _notify)
{
    return _sys_bus_set_raw(_id, SYS_BUS_TYPE_U32, sizeof(uint32_t), &_val, _notify, false);
}
int sys_bus_set_u32_from_listener(SYSTEM_BUS_ID _id, uint32_t _val)
{
    return _sys_bus_set_raw(_id, SYS_BUS_TYPE_U32, sizeof(uint32_t), &_val, false, true);
}

/* --- float --- */
int sys_bus_get_float(SYSTEM_BUS_ID _id, float *_p_val)
{
    return _sys_bus_get_raw(_id, SYS_BUS_TYPE_FLOAT, sizeof(float), _p_val, false, SYS_BUS_DEFAULT_TMO);
}
int sys_bus_get_float_from_listener(SYSTEM_BUS_ID _id, float *_p_val)
{
    return _sys_bus_get_raw(_id, SYS_BUS_TYPE_FLOAT, sizeof(float), _p_val, true, K_NO_WAIT);
}
int sys_bus_set_float(SYSTEM_BUS_ID _id, float _val, bool _notify)
{
    return _sys_bus_set_raw(_id, SYS_BUS_TYPE_FLOAT, sizeof(float), &_val, _notify, false);
}
int sys_bus_set_float_from_listener(SYSTEM_BUS_ID _id, float _val)
{
    return _sys_bus_set_raw(_id, SYS_BUS_TYPE_FLOAT, sizeof(float), &_val, false, true);
}

/***************************************************************************************************
 *                              НОВЫЙ API: ЗАПРОСЫ К СЕРВЕРУ (k_msgq)
 **************************************************************************************************/

int sys_bus_req_bool(SYSTEM_BUS_ID _id, bool _val, struct k_sem *_p_sync, uint8_t *_p_ret, k_timeout_t _tmo)
{
    server_data_t data = { .sd_bool = _val };
    return _sys_bus_req_raw(_id, SYS_BUS_TYPE_BOOL, data, _p_sync, _p_ret, _tmo);
}

int sys_bus_req_u8(SYSTEM_BUS_ID _id, uint8_t _val, struct k_sem *_p_sync, uint8_t *_p_ret, k_timeout_t _tmo)
{
    server_data_t data = { .sd_u8 = _val };
    return _sys_bus_req_raw(_id, SYS_BUS_TYPE_U8, data, _p_sync, _p_ret, _tmo);
}

int sys_bus_req_u16(SYSTEM_BUS_ID _id, uint16_t _val, struct k_sem *_p_sync, uint8_t *_p_ret, k_timeout_t _tmo)
{
    server_data_t data = { .sd_u16 = _val };
    return _sys_bus_req_raw(_id, SYS_BUS_TYPE_U16, data, _p_sync, _p_ret, _tmo);
}

int sys_bus_req_u32(SYSTEM_BUS_ID _id, uint32_t _val, struct k_sem *_p_sync, uint8_t *_p_ret, k_timeout_t _tmo)
{
    server_data_t data = { .sd_uint = _val };
    return _sys_bus_req_raw(_id, SYS_BUS_TYPE_U32, data, _p_sync, _p_ret, _tmo);
}

int sys_bus_req_float(SYSTEM_BUS_ID _id, float _val, struct k_sem *_p_sync, uint8_t *_p_ret, k_timeout_t _tmo)
{
    server_data_t data = { .sd_float = _val };
    return _sys_bus_req_raw(_id, SYS_BUS_TYPE_FLOAT, data, _p_sync, _p_ret, _tmo);
}

/***************************************************************************************************
 *                              НОВЫЙ API: БИТОВЫЕ ОПЕРАЦИИ (U32)
 **************************************************************************************************/

int sys_bus_bit_set(SYSTEM_BUS_ID _id, uint8_t _bit_idx)
{
    return (_bit_idx > 31U) ? -EINVAL : _sys_bus_modify_bits_u32(_id, (1U << _bit_idx), 0U, false, false);
}
int sys_bus_bit_set_from_listener(SYSTEM_BUS_ID _id, uint8_t _bit_idx)
{
    return (_bit_idx > 31U) ? -EINVAL : _sys_bus_modify_bits_u32(_id, (1U << _bit_idx), 0U, false, true);
}

int sys_bus_bit_clear(SYSTEM_BUS_ID _id, uint8_t _bit_idx)
{
    return (_bit_idx > 31U) ? -EINVAL : _sys_bus_modify_bits_u32(_id, 0U, (1U << _bit_idx), false, false);
}
int sys_bus_bit_clear_from_listener(SYSTEM_BUS_ID _id, uint8_t _bit_idx)
{
    return (_bit_idx > 31U) ? -EINVAL : _sys_bus_modify_bits_u32(_id, 0U, (1U << _bit_idx), false, true);
}

int sys_bus_bit_set_if_needed(SYSTEM_BUS_ID _id, uint8_t _bit_idx)
{
    return (_bit_idx > 31U) ? -EINVAL : _sys_bus_modify_bits_u32(_id, (1U << _bit_idx), 0U, true, false);
}

int sys_bus_bit_clear_if_needed(SYSTEM_BUS_ID _id, uint8_t _bit_idx)
{
    return (_bit_idx > 31U) ? -EINVAL : _sys_bus_modify_bits_u32(_id, 0U, (1U << _bit_idx), true, false);
}

int sys_bus_mask_set(SYSTEM_BUS_ID _id, uint32_t _mask)
{
    return _sys_bus_modify_bits_u32(_id, _mask, 0U, false, false);
}
int sys_bus_mask_set_from_listener(SYSTEM_BUS_ID _id, uint32_t _mask)
{
    return _sys_bus_modify_bits_u32(_id, _mask, 0U, false, true);
}

int sys_bus_mask_clear(SYSTEM_BUS_ID _id, uint32_t _mask)
{
    return _sys_bus_modify_bits_u32(_id, 0U, _mask, false, false);
}
int sys_bus_mask_clear_from_listener(SYSTEM_BUS_ID _id, uint32_t _mask)
{
    return _sys_bus_modify_bits_u32(_id, 0U, _mask, false, true);
}

int sys_bus_bit_get(SYSTEM_BUS_ID _id, uint8_t _bit_idx, bool *_p_val)
{
    uint32_t val = 0;
    int      ret = 0;

    if ((_bit_idx > 31U) || (_p_val == NULL))
    {
        return -EINVAL;
    }

    ret = sys_bus_get_u32(_id, &val);
    if (ret == 0)
    {
        *_p_val = ((val & (1U << _bit_idx)) != 0U);
    }
    return ret;
}

int sys_bus_bit_get_from_listener(SYSTEM_BUS_ID _id, uint8_t _bit_idx, bool *_p_val)
{
    uint32_t val = 0;
    int      ret = 0;

    if ((_bit_idx > 31U) || (_p_val == NULL))
    {
        return -EINVAL;
    }

    ret = sys_bus_get_u32_from_listener(_id, &val);
    if (ret == 0)
    {
        *_p_val = ((val & (1U << _bit_idx)) != 0U);
    }
    return ret;
}

/***************************************************************************************************
 *                           НОВЫЙ API: ОЧЕРЕДИ (QUEUE_ONLY) И CAN/UART
 **************************************************************************************************/

int sys_bus_queue_push_bool(SYSTEM_BUS_ID _id, const bool *_p_val, k_timeout_t _tmo)
{
    return _sys_bus_queue_put_raw(_id, _p_val, sizeof(bool), _tmo);
}
int sys_bus_queue_push_u8(SYSTEM_BUS_ID _id, const uint8_t *_p_val, k_timeout_t _tmo)
{
    return _sys_bus_queue_put_raw(_id, _p_val, sizeof(uint8_t), _tmo);
}
int sys_bus_queue_push_char(SYSTEM_BUS_ID _id, const char *_p_val, k_timeout_t _tmo)
{
    return _sys_bus_queue_put_raw(_id, _p_val, sizeof(char), _tmo);
}
int sys_bus_queue_push_u16(SYSTEM_BUS_ID _id, const uint16_t *_p_val, k_timeout_t _tmo)
{
    return _sys_bus_queue_put_raw(_id, _p_val, sizeof(uint16_t), _tmo);
}
int sys_bus_queue_push_u32(SYSTEM_BUS_ID _id, const uint32_t *_p_val, k_timeout_t _tmo)
{
    return _sys_bus_queue_put_raw(_id, _p_val, sizeof(uint32_t), _tmo);
}
int sys_bus_queue_push_float(SYSTEM_BUS_ID _id, const float *_p_val, k_timeout_t _tmo)
{
    return _sys_bus_queue_put_raw(_id, _p_val, sizeof(float), _tmo);
}
int sys_bus_queue_push_can(SYSTEM_BUS_ID _id, const system_can_message_t *_p_val, k_timeout_t _tmo)
{
    return _sys_bus_queue_put_raw(_id, _p_val, sizeof(system_can_message_t), _tmo);
}

int sys_bus_get_can(SYSTEM_BUS_ID _id, system_can_message_t *_p_val)
{
    return _sys_bus_get_msg_raw(_id, _p_val, sizeof(system_can_message_t), false);
}
int sys_bus_get_can_from_listener(SYSTEM_BUS_ID _id, system_can_message_t *_p_val)
{
    return _sys_bus_get_msg_raw(_id, _p_val, sizeof(system_can_message_t), true);
}

int sys_bus_get_uart_msg(SYSTEM_BUS_ID _id, uint8_t *_p_val)
{
    return _sys_bus_get_msg_raw(_id, _p_val, sizeof(uint8_t), false);
}
int sys_bus_get_uart_msg_from_listener(SYSTEM_BUS_ID _id, uint8_t *_p_val)
{
    return _sys_bus_get_msg_raw(_id, _p_val, sizeof(uint8_t), true);
}

int sys_bus_get_u16_msg(SYSTEM_BUS_ID _id, uint16_t *_p_val)
{
    return _sys_bus_get_msg_raw(_id, _p_val, sizeof(uint16_t), false);
}
int sys_bus_get_u16_msg_from_listener(SYSTEM_BUS_ID _id, uint16_t *_p_val)
{
    return _sys_bus_get_msg_raw(_id, _p_val, sizeof(uint16_t), true);
}

int sys_bus_listener_attach(const struct zbus_observer *_p_listener, SYSTEM_BUS_ID _id)
{
    const struct system_bus_handler *p_handler = _get_handler(_id);

    if ((p_handler == NULL) || (p_handler->channel == NULL) || (_p_listener == NULL))
    {
        return -EINVAL;
    }
    return zbus_chan_add_obs(p_handler->channel, _p_listener, K_NO_WAIT);
}

/***************************************************************************************************
 *                           LEGACY-ОБЁРТКИ (ПОЛНАЯ ОБРАТНАЯ СОВМЕСТИМОСТЬ)
 **************************************************************************************************/

int serever_set_bool(SYSTEM_BUS_ID id, bool _val, struct k_sem *sync, uint8_t *ret)
{
    return sys_bus_req_bool(id, _val, sync, ret, SYS_BUS_DEFAULT_TMO);
}
int serever_set_u32(SYSTEM_BUS_ID id, uint32_t _val, struct k_sem *sync, uint8_t *ret)
{
    return sys_bus_req_u32(id, _val, sync, ret, SYS_BUS_DEFAULT_TMO);
}
int serever_set_real(SYSTEM_BUS_ID id, float _val, struct k_sem *sync, uint8_t *ret)
{
    return sys_bus_req_float(id, _val, sync, ret, SYS_BUS_DEFAULT_TMO);
}

int bus_set_bool(SYSTEM_BUS_ID id, bool _val, bool notifycation)
{
    return sys_bus_set_bool(id, _val, notifycation);
}
int bus_set_u8(SYSTEM_BUS_ID id, uint8_t _val, bool notifycation)
{
    const struct system_bus_handler *h = _get_handler(id);
    if ((h != NULL) && (h->channel_type == SYS_BUS_TYPE_U32))
    {
        return _sys_bus_set_raw(id, SYS_BUS_TYPE_U32, sizeof(uint8_t), &_val, notifycation, false);
    }
    return sys_bus_set_u8(id, _val, notifycation);
}
int bus_set_u16(SYSTEM_BUS_ID id, uint16_t _val, bool notifycation)
{
    return sys_bus_set_u16(id, _val, notifycation);
}
int bus_set_u32(SYSTEM_BUS_ID id, uint32_t _val, bool notifycation)
{
    return sys_bus_set_u32(id, _val, notifycation);
}
int bus_set_float(SYSTEM_BUS_ID id, float _val, bool notifycation)
{
    return sys_bus_set_float(id, _val, notifycation);
}

int bus_get_bool(SYSTEM_BUS_ID id, bool *_val)     { return sys_bus_get_bool(id, _val); }
int bus_get_u16(SYSTEM_BUS_ID id, uint16_t *_val)  { return sys_bus_get_u16(id, _val); }
int bus_get_u32(SYSTEM_BUS_ID id, uint32_t *_val)  { return sys_bus_get_u32(id, _val); }
int bus_get_real(SYSTEM_BUS_ID id, float *_val)    { return sys_bus_get_float(id, _val); }

int bus_get_u8(SYSTEM_BUS_ID id, uint8_t *_val)
{
    const struct system_bus_handler *h = _get_handler(id);
    if ((h != NULL) && (h->channel_type == SYS_BUS_TYPE_U32))
    {
        return _sys_bus_get_raw(id, SYS_BUS_TYPE_U32, sizeof(uint8_t), _val, false, SYS_BUS_DEFAULT_TMO);
    }
    return sys_bus_get_u8(id, _val);
}

int server_get_real_fast(SYSTEM_BUS_ID id, float *_val)
{
    return _sys_bus_get_raw(id, SYS_BUS_TYPE_FLOAT, sizeof(float), _val, false, K_MSEC(1));
}

int bus_set_bit(SYSTEM_BUS_ID id, uint8_t bit_index)             { return sys_bus_bit_set(id, bit_index); }
int bus_clear_bit(SYSTEM_BUS_ID id, uint8_t bit_index)           { return sys_bus_bit_clear(id, bit_index); }
int bus_set_bit_if_needed(SYSTEM_BUS_ID id, uint8_t bit_index)   { return sys_bus_bit_set_if_needed(id, bit_index); }
int bus_clear_bit_if_needed(SYSTEM_BUS_ID id, uint8_t bit_index) { return sys_bus_bit_clear_if_needed(id, bit_index); }
int bus_get_bit(SYSTEM_BUS_ID id, uint8_t bit_index, bool *val)  { return sys_bus_bit_get(id, bit_index, val); }
int bus_set_mask(SYSTEM_BUS_ID id, uint32_t mask)                { return sys_bus_mask_set(id, mask); }
int bus_clear_mask(SYSTEM_BUS_ID id, uint32_t mask)              { return sys_bus_mask_clear(id, mask); }

int bus_set_can(SYSTEM_BUS_ID id, system_can_message_t *_val)
{
    return sys_bus_queue_push_can(id, _val, SYS_BUS_DEFAULT_TMO);
}

int bus_get_can(SYSTEM_BUS_ID id, system_can_message_t *_val)
{
    return sys_bus_get_can_from_listener(id, _val);
}

int bus_set_uart(SYSTEM_BUS_ID id, const uint8_t *_val)
{
    return sys_bus_queue_push_u8(id, _val, SYS_BUS_DEFAULT_TMO);
}

int bus_get_uart(SYSTEM_BUS_ID id, uint8_t *_val)
{
    return sys_bus_get_uart_msg_from_listener(id, _val);
}

int bus_listener_attach(const struct zbus_observer *listener, SYSTEM_BUS_ID id)
{
    return sys_bus_listener_attach(listener, id);
}