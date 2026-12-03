import serial
import time

class SCPIBench:
    def __init__(self, port: str, baudrate: int = 115200, timeout: float = 2.0, debug: bool = False):
        self.debug = debug
        self.log(f"Connecting to SCPI bench on {port}...")
        self.ser = serial.Serial(port=port, baudrate=baudrate, timeout=timeout)
        time.sleep(0.5)
        self.clear_buffer()

    def log(self, message: str):
        """Вспомогательная функция отладочного вывода"""
        if self.debug:
            print(message)

    def clear_buffer(self):
        self.ser.reset_input_buffer()

    def send(self, command: str):
        if not command.endswith('\n'):
            command += '\n'
        self.log(f"  [SCPI SEND] TX: '{command.strip()}'")
        self.ser.write(command.encode("utf-8"))
        time.sleep(0.05)

    def query(self, command: str) -> str:
        self.clear_buffer()
        if not command.endswith('\n'):
            command += '\n'
        self.ser.write(command.encode("utf-8"))
        time.sleep(0.05)
        response = self.ser.readline().decode("utf-8", errors="replace").strip()
        self.log(f"  [SCPI QUERY] TX: '{command.strip()}' | RX: '{response}'")
        return response

    def send_with_opc(self, command: str, timeout: float = 5.0) -> bool:
        full_cmd = f"{command}; *OPC?"
        start_time = time.time()
        response = self.query(full_cmd)
        
        if response.strip() == "1":
            self.log(f"  [SCPI OPC OK] Executed in {time.time() - start_time:.3f}s")
            return True
        else:
            self.log(f"  [SCPI OPC FAIL] Expected '1', got '{response}'")
            return False

    def close(self):
        if self.ser.is_open:
            self.ser.close()
            self.log("SCPI bench connection closed.")