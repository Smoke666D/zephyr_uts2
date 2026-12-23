/**
 *  @file       scpi_can.h
 *
 *  @date       2026.12.22
 *  @author     <Author Name> (<email>)
 *
 *  @brief      Публичный интерфейс обработчиков SCPI-команд для шин CAN и CAN FD
 *  @details    Содержит автодетект активных каналов CAN/FDCAN в DeviceTree (1..3)
 *              и прототипы SCPI-колбэков с учётом CONFIG_CAN и CONFIG_CAN_FD_MODE.
 */
#ifndef SCPI_CAN_H_
#define SCPI_CAN_H_

/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/

#include "scpi/scpi.h"

#include <zephyr/devicetree.h>

#ifdef __cplusplus
extern "C" {
#endif

/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/

#if defined(CONFIG_CAN)

/* Автодетект активных каналов CAN / FDCAN (status = "okay" в DeviceTree) */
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

#if defined(CAN1_NODE) || defined(CAN2_NODE) || defined(CAN3_NODE)
    #define SCPI_CAN_ENABLED 1
#else
    #define SCPI_CAN_ENABLED 0
#endif

#else /* CONFIG_CAN */

    #define SCPI_CAN_ENABLED 0

#endif /* CONFIG_CAN */

/***************************************************************************************************
 *                                   PUBLIC FUNCTION PROTOTYPES
 **************************************************************************************************/

#if (SCPI_CAN_ENABLED == 1)

/**
 *  @brief      Установка скорости обмена CAN:BAUDrate <1..3>, <nominal>[, <data_phase>]
 */
scpi_result_t cmd_can_baud(scpi_t *const _p_ctx);

/**
 *  @brief      Запрос скоростей обмена CAN:BAUDrate? <1..3>
 */
scpi_result_t cmd_can_baud_q(scpi_t *const _p_ctx);

/**
 *  @brief      Установка Sample Point CAN:SAMPlepoint <1..3>, <nom_sp>[, <data_sp>]
 */
scpi_result_t cmd_can_sample_point(scpi_t *const _p_ctx);

/**
 *  @brief      Запрос Sample Point CAN:SAMPlepoint? <1..3>
 */
scpi_result_t cmd_can_sample_point_q(scpi_t *const _p_ctx);

/**
 *  @brief      Управление режимом listen-only канала CAN:LISTen[:STATe] <1..3>, <ON|OFF>
 */
scpi_result_t cmd_can_listen(scpi_t *const _p_ctx);

/**
 *  @brief      Запрос режима listen-only канала CAN:LISTen[:STATe]? <1..3>
 */
scpi_result_t cmd_can_listen_q(scpi_t *const _p_ctx);

/**
 *  @brief      Включение/выключение канала CAN[:STATe] <1..3>, <ON|OFF>
 */
scpi_result_t cmd_can_state(scpi_t *const _p_ctx);

/**
 *  @brief      Передача классического кадра CAN:TRANsmit <1..3>, <id>, "<hex_data>"
 */
scpi_result_t cmd_can_transmit(scpi_t *const _p_ctx);

#if defined(CONFIG_CAN_FD_MODE)
/**
 *  @brief      Передача кадра CAN FD: CAN:TRANsmit:FD <1..3>, <id>, "<hex_data>"[, <brs>]
 */
scpi_result_t cmd_can_transmit_fd(scpi_t *const _p_ctx);
#endif /* CONFIG_CAN_FD_MODE */

/**
 *  @brief      Вычитка принятого кадра CAN:RECEive? <1..3>
 */
scpi_result_t cmd_can_receive_q(scpi_t *const _p_ctx);

/**
 *  @brief      Запрос количества принятых кадров в RX-очереди CAN:COUNt? <1..3>
 */
scpi_result_t cmd_can_count_q(scpi_t *const _p_ctx);

/**
 *  @brief      Очистка RX-очереди канала CAN:CLEar <1..3>
 */
scpi_result_t cmd_can_clear(scpi_t *const _p_ctx);

/**
 *  @brief      Запрос текущего состояния контроллера CAN:STATus? <1..3>
 */
scpi_result_t cmd_can_status_q(scpi_t *const _p_ctx);


scpi_result_t cmd_can_reset(scpi_t *_context);

#endif /* SCPI_CAN_ENABLED == 1 */

#ifdef __cplusplus
}
#endif

#endif /* SCPI_CAN_H_ */