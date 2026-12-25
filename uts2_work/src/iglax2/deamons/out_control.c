#include "gpio_bus_ctrl.h"
#include "system_define.h"

typedef enum {
    OUTPUT_OD1 = 0,
    OUTPUT_OD2,
    OUTPUT_OD3,
    OUTPUT_OD4,
    OUTPUT_OD5,
    OUTPUT_OD6,
    OUTPUT_OD7,
    OUTPUT_OD8,
    OUTPUT_OD9,
    OUTPUT_OD10,
    OUTPUT_OD11,
    OUTPUT_IN3_PU_ON,
    OUTPUT_IN4_PU_ON,
    OUTPUT_P,
    OUTPUT_LIN1_PU,
    OUTPUT_LIN2_PU,
    OUTPUT_LIN_SLEEP,
    OUTPUT_LIN_BREAK,
    OUTPUT_CAN1_STB,
    OUTPUT_CAN2_STB,
    OUTPUT_CAN3_STB,
 //   OUTPUT_GSM_PWR_ON,
    OUT_CONTROL_LINE_CNT
} out_names_t;

typedef struct out_control_line_msg {
    bool state[OUT_CONTROL_LINE_CNT];
} out_control_line_msg;

static const struct gpio_dt_spec out_switches[OUT_CONTROL_LINE_CNT] = {
    GPIO_DT_SPEC_GET(DT_NODELABEL(od1), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(od2), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(od3), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(od4), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(od5), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(od6), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(od7), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(od8), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(od9), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(od10), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(od11), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(pd_on_in3), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(pd_on_in4), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(out_gate), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(lin1_pullup), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(lin2_pullup), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(lin_sleep), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(lin_break), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(can1_stb), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(can2_stb), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(can3_stb), gpios),
  //  GPIO_DT_SPEC_GET(DT_NODELABEL(gsm_pw_on), gpios),    
};

GPIO_BUS_CTRL_DEFINE(out_ctl,
                     out_control_chan,
                     struct out_control_line_msg,
                     out_switches,
                     OD1,
                     OUT_CONTROL_LINE_CNT,
                     OUT_CTL_K_WORK,
                     OUT_CTL_INIT_LEVEL,
                     OUT_CTL_INIT_PRIOR,
                     true,
                     GPIO_BUS_SEC_NONE);

SERVER_OUT_CHANNEL_DEFINE(OD1,       &out_control_chan, OUTPUT_OD1,       BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(OD2,       &out_control_chan, OUTPUT_OD2,       BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(OD3,       &out_control_chan, OUTPUT_OD3,       BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(OD4,       &out_control_chan, OUTPUT_OD4,       BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(OD5,       &out_control_chan, OUTPUT_OD5,       BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(OD6,       &out_control_chan, OUTPUT_OD6,       BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(OD7,       &out_control_chan, OUTPUT_OD7,       BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(OD8,       &out_control_chan, OUTPUT_OD8,       BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(OD9,       &out_control_chan, OUTPUT_OD9,       BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(OD10,      &out_control_chan, OUTPUT_OD10,      BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(OD11,      &out_control_chan, OUTPUT_OD11,      BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(IN3_PU_ON, &out_control_chan, OUTPUT_IN3_PU_ON, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(IN4_PU_ON, &out_control_chan, OUTPUT_IN4_PU_ON, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(OUT_P,     &out_control_chan, OUTPUT_P,         BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(LIN1_PU,   &out_control_chan, OUTPUT_LIN1_PU,   BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(LIN2_PU,   &out_control_chan, OUTPUT_LIN2_PU,   BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(LIN_SLEEP, &out_control_chan, OUTPUT_LIN_SLEEP, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(LIN_BREAK, &out_control_chan, OUTPUT_LIN_BREAK, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(CAN1_STB,  &out_control_chan, OUTPUT_CAN1_STB,  BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(CAN2_STB,  &out_control_chan, OUTPUT_CAN2_STB,  BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(CAN3_STB,  &out_control_chan, OUTPUT_CAN3_STB,  BOOL_DATA);
//SERVER_OUT_CHANNEL_DEFINE(GSM_PWR_ON,  &out_control_chan, OUTPUT_GSM_PWR_ON,  BOOL_DATA);
