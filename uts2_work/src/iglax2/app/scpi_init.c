/**
 *  @file       spci_uts2.c
 *  @headerfile spci_uts2.h
 *
 *  @date       2026.11.11
 *  @author     Dymov Igor
 *
 *  @brief      Сервер парсера SCPI-команд для контрольно-измерительного стенда UTS2 (SEGGER RTT)
 *  @details    Обеспечивает прием и отправку команд через выделенный канал SEGGER RTT (Channel 1)
 *              и выполнение задач в едином потоке воркера (APPLICATION_WORKER).
 *              Channel 0 оставлен для системных логов и printk.
 */

/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <SEGGER_RTT.h>
#include <zephyr/logging/log.h>
#include "app_worker.h"
#include "scpi/scpi.h"
#include "scpi/ieee488.h"

#include "spci_iglax2.h"
#include "system_bus_model.h"

LOG_MODULE_REGISTER(usb_smp, LOG_LEVEL_INF);
/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/
#define SCPI_RTT_CHANNEL        0       // Канал 1 (Канал 0 занят системной консолью/логами Zephyr)
#define SCPI_RTT_UP_BUF_SIZE    512     // Размер буфера передачи (МК -> ПК)
#define SCPI_RTT_DOWN_BUF_SIZE  256     // Размер буфера приема (ПК -> МК)

#define SCPI_INPUT_BUF_LEN      256
#define SCPI_ERROR_QUEUE_SIZE   16

#define RTT_POLL_FAST_MS        1U      // Период опроса во время активного приема данных
#define RTT_POLL_IDLE_MS        5U      // Период опроса в режиме ожидания

/***************************************************************************************************
 *                                   PRIVATE FUNCTION PROTOTYPES
 **************************************************************************************************/
static size_t        _scpi_write(scpi_t *_context, const char *_data, size_t _len);
static int           _scpi_error(scpi_t *_context, int_fast16_t _err);
static scpi_result_t _scpi_reset(scpi_t *_context);
static void          _scpi_rx_work_handler(struct k_work *_work);
static int           _scpi_server_init(void);

/***************************************************************************************************
 *                                           PRIVATE DATA
 **************************************************************************************************/
static char                    scpi_input_buffer[SCPI_INPUT_BUF_LEN];
static scpi_error_t            scpi_error_queue_data[SCPI_ERROR_QUEUE_SIZE];
static scpi_t                  scpi_context;


/* Отложенная задача для опроса RTT буфера в контексте APPLICATION_WORKER */
static struct k_work_delayable scpi_rx_work;

// Интерфейс коллбэков парсера SCPI
static scpi_interface_t scpi_interface = 
{
    .error   = _scpi_error,
    .write   = _scpi_write,
    .control = NULL,
    .flush   = NULL,
    .reset   = _scpi_reset,
};

// Таблица команд контрольно-измерительного стенда
static const scpi_command_t scpi_commands[] = 
{
    // Обязательные IEEE 488.2 команды
    { .pattern = "*IDN?",                       .callback = scpi_cmd_idn_q          },
    { .pattern = "*RST",                        .callback = scpi_cmd_rst            },
    { .pattern = "*CLS",                        .callback = scpi_cmd_cls            },
    { .pattern = "*OPC",                        .callback = scpi_cmd_opc            },     
    { .pattern = "*OPC?",                       .callback = scpi_cmd_opc_q          },   

    // Управление выходами питания
    { .pattern = "OUTPut:OD[:STATe]",           .callback = cmd_output_state        },
    { .pattern = "OUTPut:OD[:STATe]?",          .callback = cmd_output_state_q      },   
    { .pattern = "SENSe:ACCeleration[:DATA]?",  .callback = cmd_sense_accel_q,      },
    { .pattern = "INPut:DIN[:STATe]?",          .callback = cmd_input_din_state_q,  },
    { .pattern = "INPut:DIN:FILTer",            .callback = cmd_input_din_filter,   },
    { .pattern = "INPut:DIN:PULLup",             .callback = cmd_input_din_pullup,  }, 
    { .pattern = "INPut:DIN:PULLup?",           .callback = cmd_input_din_pullup_q, }, 
      //  { .pattern = "CAN:BAUDrate",             .callback = cmd_can_baud,              },
  //  { .pattern = "CAN:BAUDrate?",            .callback = cmd_can_baud_q,            },
   // { .pattern = "CAN:MODE",                 .callback = cmd_can_mode,              },
    { .pattern = "CAN[:STATe]",              .callback = cmd_can_state,             },
    { .pattern = "CAN:TRANsmit",             .callback = cmd_can_transmit,          },
    { .pattern = "CAN:RECEive?",             .callback = cmd_can_receive_q          },
    { .pattern = "CAN:COUNt?",               .callback = cmd_can_count_q,           },
    { .pattern = "CAN:CLEar",                .callback = cmd_can_clear,             },
  //  { .pattern = "CAN:STATus?",              .callback = cmd_can_status_q,          },
    SCPI_CMD_LIST_END
};

/***************************************************************************************************
 *                                        PUBLIC API ДЛЯ АСИНХРОННЫХ ЗАДАЧ
 **************************************************************************************************/

/**
 *  @brief      Прямая потокобезопасная отправка строки клиенту из контекста асинхронной задачи
 */
void scpi_async_send_text(const char *text)
{
    if (text != NULL) 
    {
        _scpi_write(&scpi_context, text, strlen(text));
    }
}

/***************************************************************************************************
 *                                        PRIVATE FUNCTIONS
 **************************************************************************************************/

/**
 *  @brief      Отправка данных клиенту напрямую через буфер SEGGER RTT (Channel 1)
 */
static size_t _scpi_write(scpi_t *_context, const char *_data, size_t _len) 
{
    ARG_UNUSED(_context);

    if (_data == NULL || _len == 0) 
    {
        return 0;
    }

    size_t written = SEGGER_RTT_Write(SCPI_RTT_CHANNEL, _data, _len);
    return written;
}

static int _scpi_error(scpi_t *_context, int_fast16_t _err) 
{
    if (_err == 0) 
    {
        return 0;
    }

    const char *err_desc = SCPI_ErrorTranslate(_err);

    // 1. Системный лог (уйдет в Channel 0 RTT)
    printk("[SCPI ERROR] Code: %d, Description: %s\r\n", (int)_err, err_desc);

    // 2. Ответ клиенту в Channel 1 RTT (убедитесь, что указан размер)
    char err_msg[128];
    int len = snprintf(err_msg, sizeof(err_msg), "ERR: %d, \"%s\"\r\n", (int)_err, err_desc);

    if (len > 0 && _context->interface != NULL && _context->interface->write != NULL) 
    {
        _context->interface->write(_context, err_msg, len);
    }

    return 0;
}

static scpi_result_t _scpi_reset(scpi_t *_context) 
{
    ARG_UNUSED(_context);
    return SCPI_RES_OK;
}

/**
 *  @brief      Обработчик воркера: вычитывает все принятые байты из RTT и скармливает парсеру
 *  @note       Выполняется в контексте APPLICATION_WORKER
 */
static void _scpi_rx_work_handler(struct k_work *_work)
{
    ARG_UNUSED(_work);
    uint8_t buffer[128];
    unsigned int bytes_read;
    bool has_data = false;

    // Выгребаем все доступные байты из Down-буфера Channel 1 за один проход
    while ((bytes_read = SEGGER_RTT_Read(SCPI_RTT_CHANNEL, buffer, sizeof(buffer))) > 0) 
    {
        has_data = true;
        SCPI_Input(&scpi_context, (char *)buffer, bytes_read);
    }

    // Если шли данные — опрашиваем чаще (1 мс), если простой — каждые 5 мс
    uint32_t next_delay_ms = has_data ? RTT_POLL_FAST_MS : RTT_POLL_IDLE_MS;

    app_worker_reschedule_submit(&scpi_rx_work, K_MSEC(next_delay_ms), APPLICATION_WORKER);
}

/**
 *  @brief      Инициализация сервера SCPI поверх RTT (Channel 1) и запуск поллера в воркере
 */
static int _scpi_server_init(void)
{
    

    printk("\r\n--- SCPI RTT INIT ---\r\n");

    // 3. Инициализация контекста библиотеки libscpi
    SCPI_Init(&scpi_context,
              scpi_commands,
              &scpi_interface,
              scpi_units_def,
              "Author-ALARM",           // Производитель (IDN1)
              "IGLAX2",                 // Модель        (IDN2)
              "SN123456",               // Серийный номер(IDN3)
              "v1.0.0",                 // Прошивка      (IDN4)
              scpi_input_buffer,
              SCPI_INPUT_BUF_LEN,
              scpi_error_queue_data,
              SCPI_ERROR_QUEUE_SIZE);

    SCPI_RegSet(&scpi_context, SCPI_REG_ESR, ESR_PON);

    // 4. Запуск периодического опроса RTT в очереди APPLICATION_WORKER
    k_work_init_delayable(&scpi_rx_work, _scpi_rx_work_handler);
    app_worker_reschedule_submit(&scpi_rx_work, K_NO_WAIT, APPLICATION_WORKER);

    return 0;
}

SYS_INIT(_scpi_server_init, APPLICATION, 80);
#include <zephyr/usb/usbd.h>
#include <sample_usbd.h>
#include <stm32f4xx.h>
#include <zephyr/fs/fs.h>
#include <zephyr/fs/littlefs.h>
#include <zephyr/storage/flash_map.h>
#include <string.h>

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

#define TEST_FILE_PATH "/lfs1/boot_test.txt"

static int run_littlefs_self_test(void)
{
	const struct device *flash_dev = DEVICE_DT_GET(DT_NODELABEL(mx25l128));
	struct fs_file_t file;
	const char *write_str = "MX25L128 LittleFS SPI OK!";
	char read_buf[64] = {0};
	struct fs_statvfs stats;
	int rc;
k_msleep(20);
	if (!device_is_ready(flash_dev)) {
		LOG_ERR("QSPI Flash device mx25l128 is NOT ready!");
		return -ENODEV;
	}
	LOG_INF("QSPI Flash mx25l128 ready (1-line SPI mode)");

	/* Проверяем, смонтировался ли раздел /lfs1 через fstab */
	rc = fs_statvfs("/lfs1", &stats);
	if (rc < 0) {
		LOG_WRN("/lfs1 not mounted yet (err %d), formatting...", rc);
		rc = fs_mkfs(FS_LITTLEFS, (uintptr_t)PARTITION_ID(storage_partition), NULL, 0);
		if (rc < 0) {
			LOG_ERR("LittleFS format failed: %d", rc);
			return rc;
		}
		LOG_INF("LittleFS formatted successfully");
	}

	/* Тест записи файла */
	fs_file_t_init(&file);
	rc = fs_open(&file, TEST_FILE_PATH, FS_O_CREATE | FS_O_RDWR | FS_O_TRUNC);
	if (rc < 0) {
		LOG_ERR("Failed to open %s for write: %d", TEST_FILE_PATH, rc);
		return rc;
	}

	rc = fs_write(&file, write_str, strlen(write_str));
	fs_close(&file);
	if (rc < 0) {
		LOG_ERR("Failed to write test file: %d", rc);
		return rc;
	}

	/* Тест чтения файла обратно */
	fs_file_t_init(&file);
	rc = fs_open(&file, TEST_FILE_PATH, FS_O_READ);
	if (rc < 0) {
		LOG_ERR("Failed to open %s for read: %d", TEST_FILE_PATH, rc);
		return rc;
	}

	rc = fs_read(&file, read_buf, sizeof(read_buf) - 1);
	fs_close(&file);
	if (rc < 0) {
		LOG_ERR("Failed to read test file: %d", rc);
		return rc;
	}

	if (strcmp(write_str, read_buf) != 0) {
		LOG_ERR("Verify mismatch! Wrote '%s', read '%s'", write_str, read_buf);
		return -EIO;
	}

	LOG_INF("LittleFS self-test PASSED! Read back: '%s'", read_buf);
    k_msleep(20);
	return 0;
}
SYS_INIT(run_littlefs_self_test, APPLICATION, 94);
