#ifndef GPIO_BUS_CTRL_H_
#define GPIO_BUS_CTRL_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/zbus/zbus.h>

#include "app_worker.h"
#include "system_bus_model.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Конфигурация группы GPIO-выходов (размещается во Flash/ROM) */
struct gpio_bus_ctrl_cfg {
    const struct gpio_dt_spec *pins;
    size_t pin_cnt;
    uint32_t base_id;
    const struct zbus_channel *chan;
    struct k_msgq *msgq;
    uint32_t work_id;       /* при -Wenum-conversion заменить на тип из app_worker.h */
    bool publish_on_init;
    k_work_handler_t work_cb;
    const char *name;
};

/** Рабочее состояние группы (размещается в RAM или DTCM) */
struct gpio_bus_ctrl_rt {
    struct k_work_poll work;
    struct k_poll_event events[1];
    bool *cache_state;
};

int gpio_bus_ctrl_init(const struct gpio_bus_ctrl_cfg *cfg,
                       struct gpio_bus_ctrl_rt *rt);

void gpio_bus_ctrl_process(const struct gpio_bus_ctrl_cfg *cfg,
                           struct gpio_bus_ctrl_rt *rt);

/* Атрибуты размещения памяти */
#define GPIO_BUS_SEC_NONE
#define GPIO_BUS_SEC_DTCM   __attribute__((section("DTCM")))

/**
 * @brief Декларация модуля управления группой GPIO через Zbus и k_work_poll
 *
 * @param name        Уникальный префикс внутренних символов
 * @param chan_name   Имя канала Zbus
 * @param msg_type    Тип сообщения канала (должен содержать bool[pin_cnt])
 * @param pins_arr    Массив struct gpio_dt_spec[]
 * @param base_id_val ID первого канала в системе (напр. OD1, EN_DUT2_PSU, LED1)
 * @param q_depth     Глубина очереди k_msgq
 * @param work_id_val Идентификатор воркера для app_worker_poll_submit
 * @param init_lvl    Уровень SYS_INIT
 * @param init_prio   Приоритет SYS_INIT
 * @param pub_init    Публиковать ли начальное состояние в Zbus при старте
 * @param sec_attr    GPIO_BUS_SEC_NONE или GPIO_BUS_SEC_DTCM
 */
#define GPIO_BUS_CTRL_DEFINE(_name, _chan_name, _msg_type, _pins_arr,          \
                             _base_id, _q_depth, _work_id, _init_lvl,          \
                             _init_prio, _pub_init, _sec_attr)                 \
    BUILD_ASSERT(sizeof(_msg_type) == (sizeof(bool) * ARRAY_SIZE(_pins_arr)),  \
                 #_msg_type " size must match pin array length");              \
                                                                               \
    K_MSGQ_DEFINE(_name##_rx_queue, sizeof(server_request), (_q_depth), 4);    \
                                                                               \
    ZBUS_CHAN_DEFINE(_chan_name,                                               \
                     _msg_type,                                                \
                     NULL,                                                     \
                     &_name##_rx_queue,                                        \
                     ZBUS_OBSERVERS_EMPTY,                                     \
                     ZBUS_MSG_INIT(0));                                        \
                                                                               \
    static bool _name##_cache[ARRAY_SIZE(_pins_arr)] _sec_attr;                \
    static struct gpio_bus_ctrl_rt _name##_rt _sec_attr;                       \
                                                                               \
    static void _name##_work_cb(struct k_work *work);                          \
                                                                               \
    static const struct gpio_bus_ctrl_cfg _name##_cfg = {                      \
        .pins = (_pins_arr),                                                   \
        .pin_cnt = ARRAY_SIZE(_pins_arr),                                      \
        .base_id = (_base_id),                                                 \
        .chan = &(_chan_name),                                                 \
        .msgq = &_name##_rx_queue,                                             \
        .work_id = (_work_id),                                                 \
        .publish_on_init = (_pub_init),                                        \
        .work_cb = _name##_work_cb,                                            \
        .name = #_name,                                                        \
    };                                                                         \
                                                                               \
    static void _name##_work_cb(struct k_work *work)                           \
    {                                                                          \
        ARG_UNUSED(work);                                                      \
        gpio_bus_ctrl_process(&_name##_cfg, &_name##_rt);                      \
    }                                                                          \
                                                                               \
    static int _name##_sys_init(void)                                          \
    {                                                                          \
        _name##_rt.cache_state = _name##_cache;                                \
        return gpio_bus_ctrl_init(&_name##_cfg, &_name##_rt);                  \
    }                                                                          \
                                                                               \
    SYS_INIT(_name##_sys_init, _init_lvl, _init_prio)

#ifdef __cplusplus
}
#endif

#endif /* GPIO_BUS_CTRL_H_ */