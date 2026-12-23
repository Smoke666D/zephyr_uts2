/**
 *  @file       scpi_uart.h
 *  @brief      Публичный интерфейс SCPI-модуля для управления UART / LIN (адаптивный на 1..4 канала)
 */
#ifndef SCPI_UART_H_
#define SCPI_UART_H_

#include "scpi/scpi.h"
#include <zephyr/devicetree.h>

#ifdef __cplusplus
extern "C" {
#endif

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
    #define SCPI_UART_ENABLED 1
#else
    #define SCPI_UART_ENABLED 0
#endif

/***************************************************************************************************
 *                                   PUBLIC FUNCTION PROTOTYPES
 **************************************************************************************************/
#if (SCPI_UART_ENABLED == 1)

scpi_result_t cmd_uart_baud(scpi_t *context);
scpi_result_t cmd_uart_baud_q(scpi_t *context);
scpi_result_t cmd_uart_parity(scpi_t *context);
scpi_result_t cmd_uart_parity_q(scpi_t *context);
scpi_result_t cmd_uart_stopbits(scpi_t *context);
scpi_result_t cmd_uart_stopbits_q(scpi_t *context);
scpi_result_t cmd_uart_databits(scpi_t *context);
scpi_result_t cmd_uart_databits_q(scpi_t *context);

scpi_result_t cmd_uart_transmit(scpi_t *context);
scpi_result_t cmd_uart_transmit_hex(scpi_t *context);
scpi_result_t cmd_uart_receive_q(scpi_t *context);
scpi_result_t cmd_uart_receive_hex_q(scpi_t *context);
scpi_result_t cmd_uart_count_q(scpi_t *context);
scpi_result_t cmd_uart_clear(scpi_t *context);

#endif /* SCPI_UART_ENABLED == 1 */

#ifdef __cplusplus
}
#endif

#endif /* SCPI_UART_H_ */