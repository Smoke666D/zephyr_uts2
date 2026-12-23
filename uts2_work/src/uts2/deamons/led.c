#include "gpio_bus_ctrl.h"
#include "system_define.h"

typedef enum {
    GREEN_LED = 0,
    YELLOW_LED = 1,
    RED_LED = 2,
    LED_CNT = 3
} led_ch_target_t;

typedef struct {
    bool value[LED_CNT];
} led_channel_t;

static const struct gpio_dt_spec leds[LED_CNT] = {
    GPIO_DT_SPEC_GET(DT_NODELABEL(green_led), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(yellow_led), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(red_led), gpios),
};

GPIO_BUS_CTRL_DEFINE(led_ctrl,
                     led_state_channel,
                     led_channel_t,
                     leds,
                     LED1,
                     3,
                     LED_K_WORK,
                     LED_DEAMON_INIT_LEVEL,
                     LED_DEAMON_INIT_PRIOR,
                     false,
                     GPIO_BUS_SEC_DTCM);

SERVER_OUT_CHANNEL_DEFINE(LED1, &led_state_channel, GREEN_LED,  BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(LED2, &led_state_channel, YELLOW_LED, BOOL_DATA);
SERVER_OUT_CHANNEL_DEFINE(LED3, &led_state_channel, RED_LED,    BOOL_DATA);