/**
 *  @file       scpi_modem.h
 *  @brief      SCPI-команды управления питанием и состоянием модема SIM868
 */
#ifndef SCPI_MODEM_H_
#define SCPI_MODEM_H_

#include "scpi/scpi.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 *  @brief      Включение/выключение модема MODEm[:STATe] <ON|OFF|1|0>
 */
scpi_result_t cmd_modem_state(scpi_t *const _p_ctx);

/**
 *  @brief      Запрос состояния питания модема MODEm[:STATe]?
 */
scpi_result_t cmd_modem_state_q(scpi_t *const _p_ctx);

/**
 *  @brief      Запрос статуса подключения MODEm:STATus? (OFF | BOOTING | ONLINE)
 */
scpi_result_t cmd_modem_status_q(scpi_t *const _p_ctx);

#ifdef __cplusplus
}
#endif

#endif /* SCPI_MODEM_H_ */