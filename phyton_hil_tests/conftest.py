import time
import pytest
from drivers.scpi_bench import SCPIBench
from drivers.target_rtt import TargetRTT


def clear_buffer(self, channel: int = 0):
        """Очищает буфер RTT, вычитывая из него все данные до пустоты"""
        # Читаем до тех пор, пока не получим пустой ответ
        while True:
            # Читаем небольшими порциями
            data = self.jlink.rtt_read(channel, 1024)
            # Если данных нет, значит буфер пуст
            if not data:
                break

def pytest_addoption(parser):
    """Параметры командной строки для pytest"""
    parser.addoption("--scpi-port", action="store", default="COM11", help="USB CDC COM port for SCPI bench")
    parser.addoption("--jlink-sn", action="store", default=None, type=int, help="J-Link SN")
    parser.addoption("--mcu-device", action="store", default="STM32F407VG", help="Target MCU name for J-Link")
    parser.addoption("--hil-debug", action="store_true", default=False, help="Enable verbose traffic logging (SCPI & RTT)")

@pytest.fixture(scope="session")
def bench(request):
    """Фикстура для SCPI стенда"""
    port = request.config.getoption("--scpi-port")
    debug_mode = request.config.getoption("--hil-debug")
    instrument = SCPIBench(port=port, debug=debug_mode)
    yield instrument
    instrument.close()

@pytest.fixture(scope="session")
def target(request, bench):
    """Фикстура целевого узла по RTT"""
    debug_mode = request.config.getoption("--hil-debug")
    
    if debug_mode:
        print("\n[HIL SETUP] Включение питания и JTAG...")

    print("\n[HIL SETUP] Включаем питание тестируемого узла...")
    assert bench.send_with_opc("OUTP:POW:ALL 1"), "[POWER FAIL] Ошибка включения питания стенда!"
    print("\n[HIL SETUP] Подключаем SWD к тестируемому узлу...")
    assert bench.send_with_opc("OUTP:MUX:JTAG 1"), "[MUX FAIL] Ошибка переключения JTAG!"
    assert bench.send_with_opc("OUTP:MUX JTAG_MUX_EN, ON"), "[MUX FAIL] Ошибка включения JTAG_MUX_EN!"

    time.sleep(0.9)

    # Проверка контрольных напряжений
    print("\n[HIL SETUP] Напряжения на теструемом узле...")
    volt_str = bench.query("SENSe:VOLTage? AIN_AVsense2, AIN_AVsense3, AIN_AVsense4")
    try:
        voltages = [float(v.strip()) for v in volt_str.split(",")]
        assert len(voltages) == 3, f"Ожидалось 3 канала напряжений, пришло: '{volt_str}'"
        v2, v3, v4 = voltages

       
        print(f"  [VOLTAGES] AVsense2={v2:.3f}V, AVsense3={v3:.3f}V, AVsense4={v4:.3f}V")

        assert 5.0 <= v2 <= 5.2, f"[POWER FAIL] AIN_AVsense2 ({v2:.3f}В) вне нормы [5.0 .. 5.2 В]!"
        assert 3.9 <= v3 <= 4.0, f"[POWER FAIL] AIN_AVsense3 ({v3:.3f}В) вне нормы [3.9 .. 4.0 В]!"
        assert 3.3 <= v4 <= 3.4, f"[POWER FAIL] AIN_AVsense4 ({v4:.3f}В) вне нормы [3.3 .. 3.4 В]!"

    except ValueError as e:
        pytest.fail(f"[POWER FAIL] Ошибка вольтметра '{volt_str}': {e}")

    print("\n[HIL SETUP] Питание тестуемого узла в норме!")
    time.sleep(1.5) # Загрузка Zephyr OS

    sn = request.config.getoption("--jlink-sn")
    mcu = request.config.getoption("--mcu-device")
    node = TargetRTT(serial_no=sn, target_device=mcu, debug=debug_mode)

    print("[HIL SETUP] Очистка RTT буфера от логов загрузки...")
    node.clear_buffer()

    node.send_cmd("")
    time.sleep(1.3)
    node.read_output()
    
    node.read_output()
    
    bench.send("OUTP:DOUT 1, IN; DOUT 2, IN; DOUT 3, IN; DOUT 4, IN; DOUT 5, IN; DOUT 6, IN")                
    bench.send("OUTP:DOUT 7, IN; DOUT 8, IN; DOUT 9, IN; DOUT 10, IN; DOUT 11, IN; DOUT 12, IN") 
    bench.send("OUTP:DOUT 13, IN; DOUT 14, IN; DOUT 15, IN; DOUT 16, IN")           
    
    yield node

    # Teardown
    try:
        bench.send_with_opc("OUTP:POW:ALL 0")
        bench.send_with_opc("OUTP:MUX:JTAG 0")
    except:
        pass

    node.close()