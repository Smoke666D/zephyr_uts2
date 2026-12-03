#include <zephyr/usb/usbd.h>
#include <sample_usbd.h>
#include <stm32f4xx.h>
#include <zephyr/fs/fs.h>
#include <zephyr/fs/littlefs.h>
#include <zephyr/storage/flash_map.h>
#include <string.h>

LOG_MODULE_REGISTER(usb_smp, LOG_LEVEL_INF);

#define USB_OTG_FS_DEVICE ((USB_OTG_DeviceTypeDef *)(USB_OTG_FS_PERIPH_BASE + USB_OTG_DEVICE_BASE))

USBD_DEVICE_DEFINE(igla_usbd,
		   DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0)),
		   0x2fe3, 0x0001);

USBD_DESC_LANG_DEFINE(igla_lang);
USBD_DESC_MANUFACTURER_DEFINE(igla_mfr, "IGLA");
USBD_DESC_PRODUCT_DEFINE(igla_product, "IGLA-X2 SMP Interface");

USBD_DESC_CONFIG_DEFINE(fs_cfg_desc, "FS Configuration");
USBD_CONFIGURATION_DEFINE(igla_fs_config,
			  USB_SCD_SELF_POWERED,
			  100,
			  &fs_cfg_desc);

static struct k_work_delayable usb_recovery_work;
static atomic_t usb_configured = ATOMIC_INIT(0);

static void force_vbus_valid(void)
{
	USB_OTG_FS->GCCFG &= ~USB_OTG_GCCFG_VBDEN;
	USB_OTG_FS->GOTGCTL |= USB_OTG_GOTGCTL_BVALOEN | USB_OTG_GOTGCTL_BVALOVAL;
	__DSB();
}

void igla_usb_reconnect(void)
{
	LOG_WRN("USB auto-recovery: toggling D+ pull-up...");
	atomic_set(&usb_configured, 0);

	/* Отключаем подтяжку D+ на 100 мс */
	USB_OTG_FS_DEVICE->DCTL |= USB_OTG_DCTL_SDIS;
	k_msleep(100);

	force_vbus_valid();
    k_msleep(10);
	USB_OTG_FS_DEVICE->DCTL &= ~USB_OTG_DCTL_SDIS;
}

static void usb_recovery_handler(struct k_work *work)
{
	ARG_UNUSED(work);

	/* Если за время ожидания устройство так и не сконфигурировалось — переподключаем */
	if (atomic_get(&usb_configured) == 0) {
		igla_usb_reconnect();
		/* Планируем следующую проверку через 3 секунды, пока кабель не подключат */
		k_work_reschedule(&usb_recovery_work, K_SECONDS(3));
	}
}

static void usbd_msg_cb(struct usbd_context *const ctx,
			const struct usbd_msg *msg)
{
	ARG_UNUSED(ctx);

	switch (msg->type) {
	case USBD_MSG_RESET:
		atomic_set(&usb_configured, 0);
		force_vbus_valid();
		/* Отменяем реконнект — хост уже начал общение */
		k_work_cancel_delayable(&usb_recovery_work);
		break;

	case USBD_MSG_CONFIGURATION:
		atomic_set(&usb_configured, 1);
		k_work_cancel_delayable(&usb_recovery_work);
		LOG_INF("USB host configured");
		break;

	case USBD_MSG_SUSPEND:
		atomic_set(&usb_configured, 0);
		/* Переподключаем только если шина спит больше 5 секунд */
		k_work_reschedule(&usb_recovery_work, K_SECONDS(5));
		break;

	case USBD_MSG_RESUME:
		force_vbus_valid();
		k_work_cancel_delayable(&usb_recovery_work);
		break;

	default:
		break;
	}
}



static int usb_cdc_sys_init(void)
{
	int err;

 

	k_work_init_delayable(&usb_recovery_work, usb_recovery_handler);

	err = usbd_add_descriptor(&igla_usbd, &igla_lang);
	if (err) {
		return err;
	}
	err = usbd_add_descriptor(&igla_usbd, &igla_mfr);
	if (err) {
		return err;
	}
	err = usbd_add_descriptor(&igla_usbd, &igla_product);
	if (err) {
		return err;
	}
	err = usbd_add_configuration(&igla_usbd, USBD_SPEED_FS, &igla_fs_config);
	if (err) {
		return err;
	}
	err = usbd_register_all_classes(&igla_usbd, USBD_SPEED_FS, 1, NULL);
	if (err) {
		return err;
	}

	err = usbd_msg_register_cb(&igla_usbd, usbd_msg_cb);
	if (err) {
		return err;
	}

	err = usbd_init(&igla_usbd);
	if (err) {
		LOG_ERR("usbd_init failed: %d", err);
		return err;
	}

	err = usbd_enable(&igla_usbd);
	if (err) {
		LOG_ERR("usbd_enable failed: %d", err);
		return err;
	}
k_msleep(20);
	igla_usb_reconnect();

	/* Запускаем фоновый контроль на случай, если кабель воткнут позже старта платы */
	k_work_schedule(&usb_recovery_work, K_SECONDS(3));

	LOG_INF("USB CDC ACM for MCUmgr started (with auto-reconnect)");
	return 0;
}

SYS_INIT(usb_cdc_sys_init, APPLICATION, 80);