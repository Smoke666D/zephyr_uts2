import pylink
import time

class TargetRTT:
    def __init__(self, serial_no: int = None, target_device: str = "STM32F407VG", debug: bool = False):
        self.debug = debug
        self.log(f"Connecting to target via J-Link ({target_device})...")
        
        self.jlink = pylink.JLink()
        if serial_no:
            self.jlink.open(serial_no=serial_no)
        else:
            self.jlink.open()
        
        self.jlink.set_tif(pylink.enums.JLinkInterfaces.SWD)
        self.jlink.connect(target_device)
        
        self.jlink.rtt_start()
        time.sleep(0.2)
        self.log("J-Link & RTT connected successfully.")

    def log(self, message: str):
        if self.debug:
            print(message)

    def send_cmd(self, command: str, channel: int = 0):
        self.log(f"  [RTT TX] '{command}'")
        data = list(bytearray(f"{command}\r\n", encoding="utf-8"))
        self.jlink.rtt_write(channel, data)

    def read_output(self, channel: int = 0, max_bytes: int = 1024) -> str:
        data = self.jlink.rtt_read(channel, max_bytes)
        if data:
            res = "".join([chr(b) for b in data])
            self.log(f"  [RTT RX] '{res.strip()}'")
            return res
        return ""

    def close(self):
        try:
            self.jlink.rtt_stop()
            self.jlink.close()
            self.log("J-Link connection closed.")
        except:
            pass
      
    def clear_buffer(self, channel: int = 0):
        """Очищает буфер RTT, вычитывая из него все данные до пустоты"""
        # Читаем до тех пор, пока не получим пустой ответ
        while True:
            data = self.jlink.rtt_read(channel, 1024)
            if not data:
                break