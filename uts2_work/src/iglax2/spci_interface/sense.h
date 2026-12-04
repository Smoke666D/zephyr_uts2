#pragma once

/***************************************************************************************************
 *                                         INCLUDED FILES
 **************************************************************************************************/

#include "scpi/scpi.h"
#include "scpi/error.h"
#include "scpi_func.h"

#ifdef __cplusplus
extern "C" {
#endif

/***************************************************************************************************
 *                                    PUBLIC FUNCTION PROTOTYPES
 **************************************************************************************************/

scpi_result_t cmd_sense_accel_q(scpi_t *context);
scpi_result_t cmd_sense_voltage_q(scpi_t *context);


#ifdef __cplusplus
}
#endif