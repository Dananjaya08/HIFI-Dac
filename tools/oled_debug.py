"""
OLED Live Debug Viewer for ESP32-S3 USB DAC + DSP
Connects to the USB CDC-ACM Control Port (Native USB OTG) and displays the live 128x64 OLED framebuffer.
Usage: python oled_debug.py COM<X>
"""
import sys
import json
import serial
import serial.tools.list_ports
import tkinter as tk

SCALE = 4
W, H = 128, 64


def find_cdc_port():
    if len(sys.argv) > 1:
        return sys.argv[1]
    for p in serial.tools.list_ports.comports():
        if p.vid == 0x303A and p.pid == 0x8100:
            return p.device
    return None


class OledDebugger:
    def __init__(self, port):
        self.ser = serial.Serial(port, 115200, timeout=0.3)
        self.ser.dtr = True
        self.root = tk.Tk()
        self.root.title(f"OLED Debug - {port}")
        self.root.configure(bg="#1a1a1a")

        self.canvas = tk.Canvas(self.root, width=W * SCALE, height=H * SCALE, bg="#000000", highlightthickness=2, highlightbackground="#444")
        self.canvas.pack(padx=12, pady=12)

        btn_frame = tk.Frame(self.root, bg="#1a1a1a")
        btn_frame.pack(pady=(0, 6))
        for label, code in [("UP (1)", 1), ("DOWN (2)", 2), ("OK (3)", 3), ("BACK (4)", 4)]:
            tk.Button(btn_frame, text=label, width=10, command=lambda c=code: self.send_key(c)).pack(side=tk.LEFT, padx=4)

        flip_frame = tk.Frame(self.root, bg="#1a1a1a")
        flip_frame.pack(pady=(0, 12))
        for label, m in [("Flip A1/C8", 0), ("Flip A0/C0", 1), ("Flip A1/C0", 2), ("Flip A0/C8", 3)]:
            tk.Button(flip_frame, text=label, width=10, command=lambda mode=m: self.send_flip(mode)).pack(side=tk.LEFT, padx=4)

        self.rects = [[None] * W for _ in range(H)]
        for y in range(H):
            for x in range(W):
                self.rects[y][x] = self.canvas.create_rectangle(
                    x * SCALE, y * SCALE, (x + 1) * SCALE, (y + 1) * SCALE,
                    outline="", fill="#000000"
                )

        self.poll()

    def send_key(self, code):
        try:
            self.ser.write((json.dumps({"cmd": "key", "k": code}) + "\n").encode())
            self.ser.readline()
        except Exception:
            pass

    def send_flip(self, mode):
        try:
            self.ser.write((json.dumps({"cmd": "flip", "m": mode}) + "\n").encode())
            self.ser.readline()
        except Exception:
            pass

    def poll(self):
        try:
            self.ser.reset_input_buffer()
            self.ser.write(b'{"cmd":"get_screen"}\n')
            line = self.ser.readline().decode("utf-8", "ignore").strip()
            if line:
                data = json.loads(line)
                if data.get("ok") and "fb" in data:
                    raw = bytes.fromhex(data["fb"])
                    for page in range(8):
                        for x in range(W):
                            byte = raw[page * W + x]
                            for bit in range(8):
                                y = page * 8 + bit
                                color = "#38bdf8" if (byte & (1 << bit)) else "#050505"
                                self.canvas.itemconfig(self.rects[y][x], fill=color)
        except Exception:
            pass
        self.root.after(150, self.poll)

    def run(self):
        self.root.mainloop()
        self.ser.close()


if __name__ == "__main__":
    port = find_cdc_port()
    if not port:
        print("ESP32-S3 USB DAC CDC port (VID=303A, PID=8100) not found. Pass COM port as argument.")
        sys.exit(1)
    OledDebugger(port).run()
