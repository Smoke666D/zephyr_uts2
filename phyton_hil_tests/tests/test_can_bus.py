import time
import random
import allure
import pytest

def generate_random_can_packet():
    # Генерируем CAN ID в стандартном диапазоне 256..2047 (0x100..0x7FF)
    can_id = random.randint(256, 2047)
    dlc = random.randint(1, 8)
    data_bytes = [random.randint(0, 255) for _ in range(dlc)]
    data_hex_str = " ".join(f"{b:02X}" for b in data_bytes)
    
    return {
        "id_int": can_id,        # Число (например: 657)
        "dlc": dlc,
        "data_str": data_hex_str
    }

# --- Вспомогательные функции ---

def query_bench(bench, cmd: str) -> str:
    resp = bench.query(cmd)
   # print(f"  [SCPI BENCH] TX: '{cmd}' | RX: '{resp}'")
    return resp

def send_bench(bench, cmd: str):
    #print(f"  [SCPI BENCH] TX: '{cmd}'")
    bench.send(cmd)

def query_rtt(target, cmd: str, timeout: float = 0.5) -> str:
    target.read_output()
    #print(f"  [RTT TARGET] TX: '{cmd}'")
    target.send_cmd(cmd)
    
    start_time = time.time()
    response_acc = ""
    while time.time() - start_time < timeout:
        time.sleep(0.03)
        chunk = target.read_output()
        if chunk:
            response_acc += chunk
            if "NONE" in response_acc.upper() or "," in response_acc:
                break
                
    response_acc = response_acc.strip()
   # print(f"  [RTT TARGET] RX: '{response_acc}'")
    return response_acc

def parse_can_msg(msg_str: str):
    """
    Универсальный парсер ответа CAN:RECEive?.
    Понимает и десятичный ID ('657, 4, 11 22 33 44'), и HEX ('0x291, 4, 11 22 33 44')
    """
    if not msg_str or "NONE" in msg_str.upper():
        return None
    
    target_line = ""
    for line in msg_str.splitlines():
        line_clean = line.strip()
        if "CAN:RECEIVE?" in line_clean.upper():
            continue
        if "," in line_clean:
            target_line = line_clean
            break
            
    if not target_line:
        return None

    try:
        parts = [p.strip() for p in target_line.split(",")]
        if len(parts) >= 3:
            id_raw = parts[0].strip()
            # Понимает и '0x291', и '657'
            if id_raw.lower().startswith("0x"):
                can_id = int(id_raw, 16)
            else:
                can_id = int(id_raw, 10)

            dlc = int(parts[1])
            data = parts[2].upper().strip()
            return {"id_int": can_id, "dlc": dlc, "data_str": data}
    except Exception as e:
        print(f"  [PARSER ERROR] Ошибка парсинга '{target_line}': {e}")
        
    return None

def init_and_drain_can(bench, target, can_num: int):
    """Включение CAN на стенде и очистка приемников"""
    print(f"\n--- [ENABLE & DRAIN CAN{can_num}] ---")
    send_bench(bench, f"CAN:STAT {can_num}, ON")
    time.sleep(0.1)
    
    for _ in range(5):
        resp = query_bench(bench, f"CAN:RECEive? {can_num}")
        if resp == "NONE":
            break
    for _ in range(5):
        resp = query_rtt(target, f"CAN:RECEive? {can_num}")
        if "NONE" in resp.upper() or not resp:
            break


@allure.feature("CAN Bus Verification")
@allure.story("Full-Duplex CAN Transceivers Test")
class TestCanBus:

    @pytest.mark.parametrize("can_num", [3, 2, 1])
    def test_can_bench_to_target(self, bench, target, can_num):
        """Тест 1: Стенд передает -> DUT принимает"""
        allure.dynamic.title(f"CAN{can_num}: Bench -> DUT (10 random packets)")
        
        print(f"\n=======================================================")
        print(f" START TEST: CAN{can_num} (Bench -> DUT)")
        print(f"=======================================================")

        with allure.step(f"1. Включение CAN{can_num} на стенде и очистка буферов"):
           init_and_drain_can(bench, target, can_num)
           target.send_cmd("OUTPut:OD OD7, OFF; OD OD8, OFF; OD OD9, OFF; OD OD10, OFF; OD OD11, OFF;")
           target.send_cmd("CAN:STAT 1,ON")
           target.send_cmd("CAN:STAT 2,ON")
           target.send_cmd("CAN:STAT 3,ON")
           bench.send("CAN:STAT 1,ON")
           bench.send("CAN:STAT 2,ON")
           bench.send("CAN:STAT 3,ON")
        sent_packets = []
        with allure.step(f"2. Генерация и отправка 10 пакетов со Стенда (CAN{can_num})"):
            print(f"\n--- [SENDING PACKETS BENCH -> DUT] ---")
            for i in range(1, 6):
                pkt = generate_random_can_packet()
                sent_packets.append(pkt)
                
                # Теперь передаем pkt["id_int"] как ДЕСЯТИЧНОЕ ЧИСЛО (без 0x)
                cmd = f'CAN:TRAN {can_num}, {pkt["id_int"]}, "{pkt["data_str"]}"'
                send_bench(bench, cmd)
                time.sleep(0.1)

            allure.attach(str(sent_packets), name="Sent Packets", attachment_type=allure.attachment_type.TEXT)

        received_packets = []
        raw_rtt_responses = []

        with allure.step(f"3. Накопительное чтение принятых пакетов из DUT через RTT"):
            print(f"\n--- [READING PACKETS FROM DUT RTT] ---")
            
            start_poll_time = time.time()
            max_wait_timeout = 3.0
            
            while len(received_packets) < len(sent_packets) and (time.time() - start_poll_time < max_wait_timeout):
                raw_resp = query_rtt(target, f"CAN:RECEive? {can_num}")
                raw_rtt_responses.append(raw_resp)
                
                parsed = parse_can_msg(raw_resp)
                if parsed:
                    received_packets.append(parsed)
                    print(f"  [SUCCESS] Накоплено {len(received_packets)}/{len(sent_packets)} пакетов")
                else:
                    time.sleep(0.05)

            allure.attach("\n".join(raw_rtt_responses), name="Raw RTT Responses", attachment_type=allure.attachment_type.TEXT)
            allure.attach(str(received_packets), name="Parsed Packets", attachment_type=allure.attachment_type.TEXT)

        with allure.step(f"4. Проверка совпадения пакетов (CAN{can_num})"):
            print(f"\n--- [SUMMARY] Sent: {len(sent_packets)} | Received: {len(received_packets)} ---")
            assert len(received_packets) == len(sent_packets), (
                f"Принято {len(received_packets)} пакетов из {len(sent_packets)}! "
                f"Сырые ответы RTT от платы: {raw_rtt_responses}"
            )

            for idx, (sent, recv) in enumerate(zip(sent_packets, received_packets), start=1):
                assert recv["id_int"] == sent["id_int"], f"Пакет #{idx}: ID missmatch! Sent: {sent['id_int']}, Recv: {recv['id_int']}"
                assert recv["dlc"] == sent["dlc"], f"Пакет #{idx}: DLC missmatch! Sent: {sent['dlc']}, Recv: {recv['dlc']}"
                assert recv["data_str"] == sent["data_str"], f"Пакет #{idx}: Data missmatch! Sent: '{sent['data_str']}', Recv: '{recv['data_str']}'"

    @pytest.mark.parametrize("can_num", [1, 2, 3])
    def test_can_target_to_bench(self, bench, target, can_num):
        """Тест 2: DUT передает -> Стенд принимает"""
        allure.dynamic.title(f"CAN{can_num}: DUT -> Bench (10 random packets)")

        print(f"\n=======================================================")
        print(f" START TEST: CAN{can_num} (DUT -> Bench)")
        print(f"=======================================================")

        with allure.step(f"1. Включение CAN{can_num} на стенде и очистка буферов"):
            init_and_drain_can(bench, target, can_num)

        sent_packets = []
        with allure.step(f"2. Генерация и отправка 10 пакетов из DUT на Стенд (CAN{can_num})"):
            print(f"\n--- [SENDING PACKETS DUT -> BENCH] ---")
            for i in range(1, 6):
                pkt = generate_random_can_packet()
                sent_packets.append(pkt)
                
                # Тоже передаем pkt["id_int"] как целое десятичное число
                rtt_cmd = f'CAN:TRAN {can_num}, {pkt["id_int"]}, "{pkt["data_str"]}"'
                query_rtt(target, rtt_cmd)
                time.sleep(0.1)

            allure.attach(str(sent_packets), name="Sent Packets", attachment_type=allure.attachment_type.TEXT)

        received_packets = []
        raw_scpi_responses = []

        with allure.step(f"3. Накопительное чтение принятых пакетов со Стенда по SCPI"):
            print(f"\n--- [READING PACKETS FROM BENCH SCPI] ---")
            
            start_poll_time = time.time()
            max_wait_timeout = 3.0
            
            while len(received_packets) < len(sent_packets) and (time.time() - start_poll_time < max_wait_timeout):
                scpi_resp = query_bench(bench, f"CAN:RECEive? {can_num}")
                raw_scpi_responses.append(scpi_resp)
                
                parsed = parse_can_msg(scpi_resp)
                if parsed:
                    received_packets.append(parsed)
                    print(f"  [SUCCESS] Накоплено {len(received_packets)}/{len(sent_packets)} пакетов")
                else:
                    time.sleep(0.1)

            allure.attach(str(received_packets), name="Parsed Packets", attachment_type=allure.attachment_type.TEXT)

        with allure.step(f"4. Проверка совпадения пакетов (CAN{can_num})"):
            print(f"\n--- [SUMMARY] Sent: {len(sent_packets)} | Received: {len(received_packets)} ---")
            assert len(received_packets) == len(sent_packets), (
                f"Принято {len(received_packets)} пакетов из {len(sent_packets)}!"
            )

            for idx, (sent, recv) in enumerate(zip(sent_packets, received_packets), start=1):
                assert recv["id_int"] == sent["id_int"], f"Пакет #{idx}: ID missmatch! Sent: {sent['id_int']}, Recv: {recv['id_int']}"
                assert recv["dlc"] == sent["dlc"], f"Пакет #{idx}: DLC missmatch! Sent: {sent['dlc']}, Recv: {recv['dlc']}"
                assert recv["data_str"] == sent["data_str"], f"Пакет #{idx}: Data missmatch! Sent: '{sent['data_str']}', Recv: '{recv['data_str']}'"