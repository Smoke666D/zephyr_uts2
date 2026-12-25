/**
 *  @file       scpi_modem.c
 *  @brief      SCPI-управление включением/выключением и мониторингом модема SIM868
 */

/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/
#include "modem.h"

#include <errno.h>
#include <stdbool.h>
#include <zephyr/device.h>
#include <zephyr/drivers/cellular.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_event.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/pm/device.h>

LOG_MODULE_REGISTER(scpi_modem, LOG_LEVEL_INF);

/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/
#define MODEM_DEFAULT_APN "internet.mts.ru"

/* Должно совпадать с алиасом modem-cell в .overlay (либо DT_NODELABEL(sim868_modem)) */
#define MODEM_NODE DT_ALIAS(modem_cell)

#if !DT_NODE_HAS_STATUS(MODEM_NODE, okay)
#error "Modem node (alias 'modem-cell') is not defined or disabled in DeviceTree!"
#endif

/***************************************************************************************************
 *                                          PRIVATE DATA
 **************************************************************************************************/
static const struct device *const modem_dev = DEVICE_DT_GET(MODEM_NODE);
static struct net_mgmt_event_callback l4_cb;
static volatile bool is_net_connected = false;

/***************************************************************************************************
 *                                        PRIVATE FUNCTIONS
 **************************************************************************************************/

static void _l4_event_handler(struct net_mgmt_event_callback *cb,
                              uint64_t mgmt_event,
                              struct net_if *iface)
{
    ARG_UNUSED(cb);
    ARG_UNUSED(iface);

    if (mgmt_event == NET_EVENT_L4_CONNECTED)
    {
        is_net_connected = true;
        LOG_INF("SIM868: PPP/L4 CONNECTED");
    }
    else if (mgmt_event == NET_EVENT_L4_DISCONNECTED)
    {
        is_net_connected = false;
        LOG_WRN("SIM868: PPP/L4 DISCONNECTED");
    }
}

static int _scpi_modem_init(void)
{
    

    net_mgmt_init_event_callback(&l4_cb,
                                 _l4_event_handler,
                                 NET_EVENT_L4_CONNECTED | NET_EVENT_L4_DISCONNECTED);
    net_mgmt_add_event_callback(&l4_cb);
    return 0;
}

SYS_INIT(_scpi_modem_init, APPLICATION, 85);

/***************************************************************************************************
 *                                        PUBLIC FUNCTIONS
 **************************************************************************************************/

/**
 *  @brief      Включение/выключение модема: MODEm[:STATe] <ON|OFF|1|0>
 */
scpi_result_t cmd_modem_state(scpi_t *const _p_ctx)
{
    scpi_result_t res   = SCPI_RES_ERR;
    scpi_bool_t   state = FALSE;
    int           ret   = 0;

    if (SCPI_ParamBool(_p_ctx, &state, TRUE) == TRUE)
    {
        if (!device_is_ready(modem_dev))
        {
            SCPI_ErrorPush(_p_ctx, SCPI_ERROR_HARDWARE_ERROR);
        }
        else if (state == TRUE)
        {
            /* Гарантируем нужный APN перед стартом (если ещё не запущен) */
            ret = cellular_set_apn(modem_dev, MODEM_DEFAULT_APN);
            if ((ret != 0) && (ret != -EALREADY) && (ret != -EBUSY))
            {
                LOG_WRN("cellular_set_apn returned %d", ret);
            }

            /* Запуск конечного автомата модема: PWRKEY -> AT -> CMUX -> PPP */
            ret = pm_device_action_run(modem_dev, PM_DEVICE_ACTION_RESUME);
            if ((ret == 0) || (ret == -EALREADY))
            {
                LOG_INF("SIM868: power ON requested");
                res = SCPI_RES_OK;
            }
            else
            {
                LOG_ERR("SIM868 resume failed: %d", ret);
                SCPI_ErrorPush(_p_ctx, SCPI_ERROR_EXECUTION_ERROR);
            }
        }
        else
        {
            /* Штатное выключение: shutdown-скрипт (AT+CPOWD=1) -> SUSPENDED */
            ret = pm_device_action_run(modem_dev, PM_DEVICE_ACTION_SUSPEND);
            if ((ret == 0) || (ret == -EALREADY))
            {
                is_net_connected = false;
                LOG_INF("SIM868: power OFF completed");
                res = SCPI_RES_OK;
            }
            else
            {
                LOG_ERR("SIM868 suspend failed: %d", ret);
                SCPI_ErrorPush(_p_ctx, SCPI_ERROR_EXECUTION_ERROR);
            }
        }
    }

    return res;
}

/**
 *  @brief      Запрос состояния питания модема: MODEm[:STATe]?
 */
scpi_result_t cmd_modem_state_q(scpi_t *const _p_ctx)
{
    enum pm_device_state pm_state = PM_DEVICE_STATE_OFF;

    if (!device_is_ready(modem_dev))
    {
        SCPI_ErrorPush(_p_ctx, SCPI_ERROR_HARDWARE_ERROR);
        return SCPI_RES_ERR;
    }

    if (pm_device_state_get(modem_dev, &pm_state) != 0)
    {
        SCPI_ErrorPush(_p_ctx, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    SCPI_ResultBool(_p_ctx, (pm_state == PM_DEVICE_STATE_ACTIVE) ? TRUE : FALSE);
    return SCPI_RES_OK;
}

/**
 *  @brief      Запрос статуса подключения модема: MODEm:STATus?
 *  @return     OFF | BOOTING | ONLINE
 */
scpi_result_t cmd_modem_status_q(scpi_t *const _p_ctx)
{
    enum pm_device_state pm_state = PM_DEVICE_STATE_OFF;

    if (!device_is_ready(modem_dev))
    {
        SCPI_ResultMnemonic(_p_ctx, "OFF");
        return SCPI_RES_OK;
    }

    (void)pm_device_state_get(modem_dev, &pm_state);

    if (pm_state != PM_DEVICE_STATE_ACTIVE)
    {
        SCPI_ResultMnemonic(_p_ctx, "OFF");
    }
    else if (is_net_connected)
    {
        SCPI_ResultMnemonic(_p_ctx, "ONLINE");
    }
    else
    {
        SCPI_ResultMnemonic(_p_ctx, "BOOTING");
    }

    return SCPI_RES_OK;
}