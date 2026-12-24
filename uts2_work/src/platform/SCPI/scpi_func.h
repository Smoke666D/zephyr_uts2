
/***************************************************************************************************
 *                                         INCLUDED FILES
 **************************************************************************************************/
#include "scpi/scpi.h"
#include "scpi/error.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include <zephyr/kernel.h>

#ifdef __cplusplus
extern "C" {
#endif

/***************************************************************************************************
 *                                    PUBLIC FUNCTION PROTOTYPES
 **************************************************************************************************/

scpi_result_t cmd_bool_ch_state_async(scpi_t *_context, const scpi_choice_def_t * choices);
scpi_result_t cmd_bool_ch_state_sync(scpi_t *_context, const scpi_choice_def_t * choices, struct k_sem * sem);
scpi_result_t cmd_bool_ch_state_q(scpi_t *_context, const scpi_choice_def_t * choices, uint32_t choices_array_size ) ;
scpi_result_t cmd_float_ch_state_q(scpi_t *_context, const scpi_choice_def_t * choices, uint32_t choices_array_size ) ;


#ifdef __cplusplus
}
#endif

/***************************************************************************************************
 *                                           END OF FILE
 **************************************************************************************************/