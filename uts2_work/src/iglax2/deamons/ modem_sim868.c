/**
 *  @file       modem_sim868.c
 *  @brief      Out-of-tree драйвер сотового модема SIMCom SIM868 для Zephyr 4.5
 *  @details    Использует общий backend modem_cellular.h (modem_chat + CMUX + PPP).
 */

#define DT_DRV_COMPAT simcom_sim868

#include <zephyr/kernel.h>
#include <zephyr/drivers/modem/modem_cellular.h>
#include <zephyr/modem/chat.h>
#include <zephyr/modem/ppp.h>
#include <zephyr/net/ppp.h>

/* Общие матчеры из modem_cellular.h: ok_match, allow_match, imei_match, csq_match, ccid_match и др. */
MODEM_CELLULAR_COMMON_CHAT_MATCHES();

/* Неожидаемые сообщения (URC): +CREG, +CEREG, +CGREG, +CGEV, Ready и т.д. */
MODEM_CHAT_MATCHES_DEFINE(sim868_unsol_matches,
	MODEM_CELLULAR_COMMON_UNSOL_MATCHES
);

MODEM_CHAT_MATCHES_DEFINE(sim868_dial_abort_matches,
	MODEM_CHAT_MATCH("ERROR", "", NULL),
	MODEM_CHAT_MATCH("+CME ERROR:", "", NULL),
	MODEM_CHAT_MATCH("BUSY", "", NULL),
	MODEM_CHAT_MATCH("NO ANSWER", "", NULL),
	MODEM_CHAT_MATCH("NO CARRIER", "", NULL),
	MODEM_CHAT_MATCH("NO DIALTONE", "", NULL)
);

/* Скрипт отмены (при разрыве/таймауте) */
MODEM_CHAT_MATCH_DEFINE(sim868_call_ready_match, "Call Ready", "", NULL);
MODEM_CHAT_MATCH_DEFINE(sim868_sms_ready_match, "SMS Ready", "", NULL);

/* 1. Инициализация модема и вход в CMUX */
MODEM_CHAT_SCRIPT_CMDS_DEFINE(sim868_init_script_cmds,
	MODEM_CHAT_SCRIPT_CMD_RESP_NONE("AT", 300),
	MODEM_CHAT_SCRIPT_CMD_RESP_NONE("AT", 300),
	MODEM_CHAT_SCRIPT_CMD_RESP("AT", ok_match),
	MODEM_CHAT_SCRIPT_CMD_RESP("ATE0", ok_match),
	MODEM_CHAT_SCRIPT_CMD_RESP("AT+IPR=115200", ok_match),
//	MODEM_CHAT_SCRIPT_CMD_RESP("AT+IFC=2,2", ok_match),        /* RTS/CTS flow control */
	MODEM_CHAT_SCRIPT_CMD_RESP("AT+CMEE=1", ok_match),
	MODEM_CHAT_SCRIPT_CMD_RESP_MULT("AT+CGMI", cgmi_match),
	MODEM_CHAT_SCRIPT_CMD_RESP_MULT("AT+CGMM", cgmm_match),
	MODEM_CHAT_SCRIPT_CMD_RESP_MULT("AT+CGMR", cgmr_match),
	MODEM_CHAT_SCRIPT_CMD_RESP_MULT("AT+GSN", imei_match),
	MODEM_CHAT_SCRIPT_CMD_RESP("AT+CPIN?", ok_match),
	MODEM_CHAT_SCRIPT_CMD_RESP_MULT("AT+CCID", ccid_match),
	MODEM_CHAT_SCRIPT_CMD_RESP_MULT("AT+CIMI", cimi_match),
	MODEM_CHAT_SCRIPT_CMD_RESP("AT+CREG=1", ok_match),
	MODEM_CHAT_SCRIPT_CMD_RESP("AT+CGREG=1", ok_match),
	MODEM_CHAT_SCRIPT_CMD_RESP("AT+CMUX=0,0,5," STRINGIFY(CONFIG_MODEM_CMUX_MTU), ok_match)
);

MODEM_CHAT_SCRIPT_DEFINE(sim868_init_script,
			 sim868_init_script_cmds,
			 abort_matches,
			 modem_cellular_chat_callback_handler,
			 30);

/* 2. Проверка регистрации в сети 2G (GPRS) перед набором PPP */
MODEM_CHAT_SCRIPT_CMDS_DEFINE(sim868_network_script_cmds,
	MODEM_CHAT_SCRIPT_CMD_RESP("AT+CREG?", ok_match),
	MODEM_CHAT_SCRIPT_CMD_RESP("AT+CGREG?", ok_match),
	MODEM_CHAT_SCRIPT_CMD_RESP_MULT("AT+CSQ", csq_match)
);

MODEM_CHAT_SCRIPT_DEFINE(sim868_network_script,
			 sim868_network_script_cmds,
			 abort_matches,
			 modem_cellular_chat_callback_handler,
			 10);

/* 3. Поднятие PPP-сессии поверх DLCI 1 */
MODEM_CHAT_SCRIPT_CMDS_DEFINE(sim868_dial_script_cmds,
	MODEM_CHAT_SCRIPT_CMD_RESP("ATD*99***1#", connect_match)
);

MODEM_CHAT_SCRIPT_DEFINE(sim868_dial_script,
			 sim868_dial_script_cmds,
			 sim868_dial_abort_matches,
			 modem_cellular_chat_callback_handler,
			 30);

/* 4. Периодический опрос уровня сигнала и статуса регистрации */
MODEM_CHAT_SCRIPT_CMDS_DEFINE(sim868_periodic_script_cmds,
	MODEM_CHAT_SCRIPT_CMD_RESP("AT+CREG?", ok_match),
	MODEM_CHAT_SCRIPT_CMD_RESP("AT+CGREG?", ok_match),
	MODEM_CHAT_SCRIPT_CMD_RESP_MULT("AT+CSQ", csq_match)
);

MODEM_CHAT_SCRIPT_DEFINE(sim868_periodic_script,
			 sim868_periodic_script_cmds,
			 abort_matches,
			 modem_cellular_chat_callback_handler,
			 10);

/* 5. Корректное программное выключение SIM868 */
MODEM_CHAT_SCRIPT_CMDS_DEFINE(sim868_shutdown_script_cmds,
	MODEM_CHAT_SCRIPT_CMD_RESP("AT+CPOWD=1", ok_match)
);

MODEM_CHAT_SCRIPT_DEFINE(sim868_shutdown_script,
			 sim868_shutdown_script_cmds,
			 abort_matches,
			 modem_cellular_chat_callback_handler,
			 5);

/* Паспорт конфигурации модема SIM868 */
static const struct modem_cellular_vendor_config sim868_vendor_config = {
	.scripts = {
		.init     = &sim868_init_script,
		.network  = &sim868_network_script,
		.dial     = &sim868_dial_script,
		.periodic = &sim868_periodic_script,
		.shutdown = &sim868_shutdown_script,
	},
	.unsol_matches = {
		.matches = sim868_unsol_matches,
		.size    = ARRAY_SIZE(sim868_unsol_matches),
	},
	.chat_delimiter          = "\r",
	.chat_filter             = "\n",
	.power_pulse_duration_ms = 1200,  /* SIM868: минимум >= 1000 мс */
	.reset_pulse_duration_ms = 100,
	.startup_time_ms         = 5000,  /* Выход UART в готовность после PWRKEY */
	.shutdown_time_ms        = 5000,  /* Время завершения AT+CPOWD=1 */
};

/* Инициализация экземпляров по всем узлам compatible = "simcom,sim868" в DTS */
#define SIM868_DEFINE(inst)                                                                        \
	MODEM_PPP_DEFINE(MODEM_CELLULAR_INST_NAME(ppp, inst), NULL, 1500, 64);                     \
                                                                                                   \
	static struct modem_cellular_data MODEM_CELLULAR_INST_NAME(data, inst) = {                 \
		.apn = "internet.mts.ru",                                                          \
	};                                                                                         \
                                                                                                   \
	/* DLCI 3 — резервный пользовательский AT-канал (для SMS/звонков/GNSS/отладки) */          \
	MODEM_CELLULAR_DEFINE_AND_INIT_USER_PIPES(inst, (at_user, 3));                             \
                                                                                                   \
	MODEM_CELLULAR_DEFINE_INSTANCE(inst, &sim868_vendor_config, NULL)

DT_INST_FOREACH_STATUS_OKAY(SIM868_DEFINE)