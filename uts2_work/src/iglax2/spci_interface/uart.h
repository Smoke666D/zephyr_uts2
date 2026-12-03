#pragma once

#include <stdlib.h>
#include "scpi/ieee488.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include "system_bus_model.h"

scpi_result_t cmd_uart_receive_q(scpi_t *context);
scpi_result_t cmd_uart_transmit(scpi_t *context);
scpi_result_t cmd_uart_count_q(scpi_t *context);
scpi_result_t cmd_uart_clear(scpi_t *context);