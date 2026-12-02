#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/init.h>
#include <zephyr/logging/log.h>
#include <stm32f4xx_ll_adc.h>
#include "system_bus_model.h"
#include "system_define.h"

LOG_MODULE_REGISTER(app_adc, LOG_LEVEL_INF);

static const uint32_t r1_resistor_ch[2] =
{
    200000,
    22000
};

static const uint32_t r2_resistor_ch[2] =
{
    22000,
    10000
};


typedef struct adc_msg 
{
    float channels_mv[2]; // Наш тестовый буфер (8 шагов * 2 канала)
} adc_msg;  

ZBUS_CHAN_DEFINE(
    adc_data,
    struct adc_msg,
    NULL,
    NULL,
    ZBUS_OBSERVERS_EMPTY,
    ZBUS_MSG_INIT(0)
);

#define STM32F4_VREFINT_CAL_ADDR  ((const uint16_t *)0x1FFF7A2A)
#define STM32F4_VREFINT_CAL_MV    3300U
#define DEFAULT_SAMPLE_PERIOD_MS  500U

static const struct device *const adc_dev = DEVICE_DT_GET(DT_NODELABEL(adc1));

static const struct adc_channel_cfg ch10_cfg =
	ADC_CHANNEL_CFG_DT(DT_CHILD(DT_NODELABEL(adc1), channel_a));
static const struct adc_channel_cfg ch11_cfg =
	ADC_CHANNEL_CFG_DT(DT_CHILD(DT_NODELABEL(adc1), channel_b));
static const struct adc_channel_cfg ch17_cfg =
	ADC_CHANNEL_CFG_DT(DT_CHILD(DT_NODELABEL(adc1), channel_11));

/* Буфер назначения для DMA2 Stream 0 (выровнен по 32 бита) */
static uint16_t __aligned(4) dma_sample_buf[3];

static const struct adc_sequence sequence = {
	.channels    = BIT(10) | BIT(11) | BIT(17),
	.buffer      = dma_sample_buf,
	.buffer_size = sizeof(dma_sample_buf),
	.resolution  = 12,
};

/* Объекты k_poll и k_work_poll для реакции на прерывание завершения DMA */
static struct k_poll_signal adc_async_sig;
static struct k_poll_event adc_poll_event = K_POLL_EVENT_STATIC_INITIALIZER(
	K_POLL_TYPE_SIGNAL,
	K_POLL_MODE_NOTIFY_ONLY,
	&adc_async_sig,
	0
);
static struct k_work_poll adc_done_work;
static struct k_work_delayable adc_trigger_work;


static uint32_t sample_period_ms = DEFAULT_SAMPLE_PERIOD_MS;

static void process_dma_samples(void)
{
	uint16_t raw_pc0  = dma_sample_buf[0];
	uint16_t raw_pc1  = dma_sample_buf[1];
	uint16_t raw_vref = dma_sample_buf[2];

	uint16_t vref_cal = *STM32F4_VREFINT_CAL_ADDR;
	int32_t vdda_mv = (raw_vref > 0U && vref_cal > 0U)
		? ((int32_t)STM32F4_VREFINT_CAL_MV * (int32_t)vref_cal) / (int32_t)raw_vref
		: 3300;

	if (vdda_mv < 1800 || vdda_mv > 3600) 
    {
		vdda_mv = 3300;
	}

	int32_t pc0_mv = ((int32_t)raw_pc0 * vdda_mv) / 4095;
	int32_t pc1_mv = ((int32_t)raw_pc1 * vdda_mv) / 4095;

    float r1 = (float)r1_resistor_ch[0];
    float r2 =  (float)r2_resistor_ch[0];
    float pc0_f = pc0_mv * ((r1 + r2) / r2)/1000.0; 
    r1 =  (float)r1_resistor_ch[1];
    r2 =  (float)r2_resistor_ch[1];
    float pc1_f = pc1_mv * ((r1 + r2) / r2)/1000.0; 

    adc_msg msg;

    msg.channels_mv[0] = pc0_f;
    msg.channels_mv[1] = pc1_f;

   zbus_chan_pub(&adc_data, &msg, K_NO_WAIT);

	LOG_INF("DMA ADC: PC0=%f mV (%u), PC1=%f mV (%u), VDDA=%d mV",
		pc0_f, raw_pc0, pc1_f, raw_pc1, vdda_mv);
}

/* Вызывается ядром автоматически, когда прерывание DMA взводит adc_async_sig */
static void adc_done_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);

	int res = 0;
	unsigned int signaled = 0;

	k_poll_signal_check(&adc_async_sig, &signaled, &res);
	k_poll_signal_reset(&adc_async_sig);
	adc_poll_event.state = K_POLL_STATE_NOT_READY;

	if (signaled && res == 0) 
    {
		process_dma_samples();
	} 
    else if (signaled)
    {
		LOG_ERR("Async ADC DMA error: %d", res);
	}

	/* Повторно подписываем k_work_poll на следующее прерывание DMA */
	(void)k_work_poll_submit(&adc_done_work, &adc_poll_event, 1, K_FOREVER);
}

/* Периодический триггер запуска преобразования (неблокирующий) */
static void adc_trigger_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);

	int err = adc_read_async(adc_dev, &sequence, &adc_async_sig);
	if (err < 0 && err != -EBUSY)
    {
		LOG_ERR("adc_read_async failed: %d", err);
	}

	k_work_reschedule(&adc_trigger_work, K_MSEC(sample_period_ms));
}



void app_adc_set_period_ms(uint32_t period_ms)
{
	if (period_ms < 10U) 
    {
		period_ms = 10U;
	}
	sample_period_ms = period_ms;
	k_work_reschedule(&adc_trigger_work, K_MSEC(sample_period_ms));
}

static int app_adc_sys_init(void)
{
	int err;

	if (!device_is_ready(adc_dev)) 
    {
		LOG_ERR("ADC1 device not ready");
		return -ENODEV;
	}

	err = adc_channel_setup(adc_dev, &ch10_cfg);
	if (err < 0) 
    {
		return err;
	}

	err = adc_channel_setup(adc_dev, &ch11_cfg);
	if (err < 0) 
    {
		return err;
	}

	err = adc_channel_setup(adc_dev, &ch17_cfg);
	if (err < 0) 
    {
		return err;
	}
    /* Внутри app_adc_sys_init() после adc_channel_setup(): */
    LL_ADC_SetCommonPathInternalCh(__LL_ADC_COMMON_INSTANCE(ADC1),
                              LL_ADC_PATH_INTERNAL_VREFINT);

	k_poll_signal_init(&adc_async_sig);
	k_work_poll_init(&adc_done_work, adc_done_work_handler);
	k_work_init_delayable(&adc_trigger_work, adc_trigger_work_handler);

	/* Ставим k_work_poll в ожидание прерывания DMA */
	err = k_work_poll_submit(&adc_done_work, &adc_poll_event, 1, K_FOREVER);
	if (err < 0) {
		LOG_ERR("k_work_poll_submit failed: %d", err);
		return err;
	}

	/* Запускаем первый неблокирующий замер через 100 мс */
	k_work_schedule(&adc_trigger_work, K_MSEC(100));

	LOG_INF("ADC1 DMA async sampling started (@ %u ms)", sample_period_ms);
	return 0;
}

SYS_INIT(app_adc_sys_init, APPLICATION, 95);

SERVER_IN_CHANNEL_DEFINE(VDD,     &adc_data, 0, FLOAT_DATA);
SERVER_IN_CHANNEL_DEFINE(T_SENS,  &adc_data, 1, FLOAT_DATA);