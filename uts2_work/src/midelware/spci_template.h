#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include "sense.h"
#include "scpi/ieee488.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include "system_bus_model.h"

scpi_result_t get_float_ch_data_q(scpi_t *context, const scpi_choice_def_t * ch_choices, uint32_t size);
scpi_result_t get_bool_ch_data_q(scpi_t *context, const scpi_choice_def_t * ch_choices, uint32_t size);