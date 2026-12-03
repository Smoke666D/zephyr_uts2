#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include "sense.h"
#include "scpi/ieee488.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include "system_bus_model.h"

scpi_result_t get_float_ch_data_q(scpi_t *context, const scpi_choice_def_t * ch_choices, uint32_t size)
{
    int32_t channel;
    float volt_val;
    int count = 0;
    
    while (SCPI_ParamChoice(context, ch_choices, &channel, FALSE)) 
    {
        SYSTEM_BUS_GET(channel, &volt_val);        
        SCPI_ResultFloat(context, volt_val);
        count++;
    }
    if (count == 0)
    {
        for (int ch = 0; ch < size; ch++) 
        {
            SYSTEM_BUS_GET(ch_choices[ch].tag, &volt_val);                    
            SCPI_ResultFloat(context, volt_val);
        }
    }

    return SCPI_RES_OK;
}


scpi_result_t get_bool_ch_data_q(scpi_t *context, const scpi_choice_def_t * ch_choices, uint32_t size)
{
     int32_t channel;
    uint32_t val = 0;
    int count = 0;
    // Если указан конкретный канал (например: OUTP:LIN:GND? LIN1)
    while (SCPI_ParamChoice(context, ch_choices, &channel, FALSE))
    {
        SYSTEM_BUS_GET(channel, &val);
        SCPI_ResultBool(context, val == 1);
        count++;
    } 
    if (count == 0)
    {
        // Если без параметров (OUTP:LIN:GND?) -> отдаем все 4 канала через запятую
        for (int i = 0; i < size; i++) 
        {
            SYSTEM_BUS_GET(ch_choices[i].tag, &val);
            SCPI_ResultBool(context, val == 1);
        }
    }
    return SCPI_RES_OK;
}
