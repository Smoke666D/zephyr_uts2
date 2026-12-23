#include <string.h>
#include <errno.h>
#include <zephyr/logging/log.h>

#include "gpio_bus_ctrl.h"

LOG_MODULE_REGISTER(gpio_bus_ctrl, LOG_LEVEL_INF);

int gpio_bus_ctrl_init(const struct gpio_bus_ctrl_cfg *cfg,
                       struct gpio_bus_ctrl_rt *rt)
{
    int ret;
    bool *cache;

    if ((cfg == NULL) || (rt == NULL) || (rt->cache_state == NULL)) {
        return -EINVAL;
    }

    /* Явное обнуление важно, если секция DTCM не очищается startup-кодом */
    cache = rt->cache_state;
    memset(rt, 0, sizeof(*rt));
    rt->cache_state = cache;
    memset(rt->cache_state, 0, cfg->pin_cnt * sizeof(bool));

    for (size_t i = 0; i < cfg->pin_cnt; i++) {
        if (!gpio_is_ready_dt(&cfg->pins[i])) {
            LOG_ERR("[%s] GPIO pin %zu not ready", cfg->name, i);
            return -ENODEV;
        }

        ret = gpio_pin_configure_dt(&cfg->pins[i], GPIO_OUTPUT_INACTIVE);
        if (ret < 0) {
            LOG_ERR("[%s] Failed to configure pin %zu (err %d)", cfg->name, i, ret);
            return ret;
        }
    }

    if (cfg->publish_on_init) {
        ret = zbus_chan_pub(cfg->chan, rt->cache_state, K_MSEC(10));
        if (ret < 0) {
            LOG_WRN("[%s] Initial zbus_chan_pub failed (%d)", cfg->name, ret);
        }
    }

    k_poll_event_init(&rt->events[0],
                      K_POLL_TYPE_MSGQ_DATA_AVAILABLE,
                      K_POLL_MODE_NOTIFY_ONLY,
                      cfg->msgq);

    k_work_poll_init(&rt->work, cfg->work_cb);
    app_worker_poll_submit(&rt->work,
                           rt->events,
                           ARRAY_SIZE(rt->events),
                           cfg->work_id);

    LOG_INF("[%s] Initialized (%zu pins)", cfg->name, cfg->pin_cnt);
    return 0;
}

void gpio_bus_ctrl_process(const struct gpio_bus_ctrl_cfg *cfg,
                           struct gpio_bus_ctrl_rt *rt)
{
    server_request req;

    while (k_msgq_get(cfg->msgq, &req, K_NO_WAIT) == 0) {
        int err = 0;
        uint32_t ch_id = req.id - cfg->base_id;

        if (ch_id < cfg->pin_cnt) {
            if (rt->cache_state[ch_id] != req.value.sd_bool) {
                rt->cache_state[ch_id] = req.value.sd_bool;
                err = gpio_pin_set_dt(&cfg->pins[ch_id],
                                      rt->cache_state[ch_id] ? 1 : 0);
            }

            if (err == 0) {
                int pub_err = zbus_chan_pub(cfg->chan, rt->cache_state, K_MSEC(2));
                if (pub_err < 0) {
                    LOG_WRN("[%s] zbus_chan_pub failed (%d)", cfg->name, pub_err);
                }
            }
        } else {
            err = -EINVAL;
            LOG_WRN("[%s] Invalid channel id %u", cfg->name, req.id);
        }

        if (req.sync != NULL) {
            if (req.response != NULL) {
                *req.response = err;
            }
            k_sem_give(req.sync);
        }
    }

    rt->events[0].state = K_POLL_STATE_NOT_READY;
    app_worker_poll_submit(&rt->work,
                           rt->events,
                           ARRAY_SIZE(rt->events),
                           cfg->work_id);
}