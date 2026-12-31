"""Serial capture / reset helper for the ESP32-S3 AMOLED board.

usage:
  python serial_log.py log 20            # listen 20 s (passive)
  python serial_log.py reset 20          # pulse EN, then listen 20 s
  python serial_log.py send "perf"       # send a command, print 3 s of answer
  Set SPARKY_PORT env var (default: auto / COM3) or pass --port COMx.
"""
import os
import sys
import time

import serial

PORT = os.environ.get("SPARKY_PORT", "COM3")
BAUD = 115200


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "log"
    secs = float(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[2].replace(".", "", 1).isdigit() else 10.0

    ser = serial.Serial()
    ser.port = PORT
    ser.baudrate = BAUD
    ser.timeout = 0.2
    # ESP32-S3 USB-JTAG: an asserted DTR/RTS is a reset. They must be cleared
    # BEFORE the open, otherwise every attach reboots the board.
    try:
        ser.dtr = False
        ser.rts = False
    except Exception:
        pass
    ser.open()

    if mode == "reset":
        # ESP32-S3 USB-JTAG: DTR/RTS drive EN and BOOT.
        ser.setDTR(False)
        ser.setRTS(True)   # EN low
        time.sleep(0.15)
        ser.setRTS(False)  # release
        ser.setDTR(False)
        time.sleep(0.05)

    if mode == "send":
        ser.reset_input_buffer()
        ser.write((sys.argv[2] + "\r\n").encode())
        secs = float(sys.argv[3]) if len(sys.argv) > 3 else 3.0

    end = time.time() + secs
    buf = bytearray()
    while time.time() < end:
        data = ser.read(4096)
        if data:
            buf += data
            sys.stdout.write(data.decode("utf-8", "replace"))
            sys.stdout.flush()
    ser.close()


if __name__ == "__main__":
    main()