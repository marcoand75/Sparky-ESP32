"""Reset the board N times and check that every boot reaches 'robot ready' without a panic.

usage: python boot_test.py [n] [listen_seconds]
"""
import os
import sys
import time

import serial

PORT = os.environ.get("SPARKY_PORT", "COM3")
BAUD = 115200


def one_boot(listen):
    ser = serial.Serial()
    ser.port = PORT
    ser.baudrate = BAUD
    ser.timeout = 0.2
    ser.open()
    ser.setDTR(False)
    ser.setRTS(True)
    time.sleep(0.15)
    ser.setRTS(False)
    ser.setDTR(False)

    end = time.time() + listen
    buf = bytearray()
    while time.time() < end:
        data = ser.read(4096)
        if data:
            buf += data
    ser.close()
    text = buf.decode("utf-8", "replace")
    panic = "Guru Meditation" in text or "panic'ed" in text
    ready = "robot ready" in text
    return panic, ready, text


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 5
    listen = float(sys.argv[2]) if len(sys.argv) > 2 else 8.0
    ok = 0
    for i in range(1, n + 1):
        panic, ready, text = one_boot(listen)
        status = "FAIL" if (panic or not ready) else "OK"
        if status == "OK":
            ok += 1
        print(f"boot {i}/{n}: {status} (ready={ready} panic={panic})")
        if status == "FAIL":
            print("".join(text.splitlines(True)[-25:]))
        time.sleep(0.5)
    print(f"RESULT {ok}/{n} boots clean")


if __name__ == "__main__":
    main()