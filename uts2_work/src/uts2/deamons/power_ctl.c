#include "gpio_bus_ctrl.h"
#include "system_define.h"

static const struct gpio_dt_spec power_switches[] = {
    GPIO_DT_SPEC_GET(DT_NODELABEL(en_dut2), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(en_dut3), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(en_p12v), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(en_p24v), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(en_va), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(en_usb_out), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(en_usb_boot), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(en_usb_top), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(lin_slp_control), gpios),
};

typedef struct power_control_line_msg {
    bool state[ARRAY_SIZE(power_switches)];
} power_control_line_msg;

GPIO_BUS_CTRL_DEFINE(pwr_ctl,
                     discrete_control_chan,
                     struct power_control_line_msg,
                     power_switches,
                     EN_DUT2_PSU,
                     8,
                     POWER_CTL_K_WORK,
                     PWR_CTL_INIT_LEVEL,
                     PWR_CTL_INIT_PRIOR,
                     true,
                     GPIO_BUS_SEC_DTCM);

SERVER_OUT_CHANNEL_DEFINE(EN_DUT2_PSU, &discrete_control_chan, 0, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(EN_DUT3_PSU, &discrete_control_chan, 1, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(EN_P12V,     &discrete_control_chan, 2, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(EN_P24V,     &discrete_control_chan, 3, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(EN_VA,       &discrete_control_chan, 4, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(EN_USB_OUT,  &discrete_control_chan, 5, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(EN_USB_BOOT, &discrete_control_chan, 6, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(EN_USB_TOP,  &discrete_control_chan, 7, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(LIN_SLEEP,   &discrete_control_chan, 8, BOOL_DATA);

/***************************************************************************************************
 *                                           END OF FILE
 **************************************************************************************************/
