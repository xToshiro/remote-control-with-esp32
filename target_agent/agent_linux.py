#!/usr/bin/env python3
"""
Agent leve e portátil para Linux (sem rede, sem login, sem instalar Antigravity).

Uso:
  python3 agent_linux.py
  python3 agent_linux.py --port /dev/ttyACM0
"""

import argparse
import subprocess
import sys
import time
from typing import Optional

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    print("Erro: pyserial não encontrado. Instale com: pip3 install pyserial", file=sys.stderr)
    sys.exit(2)


ESP_VIDS = {0x303A, 0x10C4, 0x1A86}


def find_esp_port() -> Optional[str]:
    ports = list(serial.tools.list_ports.comports())
    for p in ports:
        if p.vid in ESP_VIDS:
            return p.device
    for p in ports:
        if "ttyACM" in p.device or "ttyUSB" in p.device:
            return p.device
    return None


def send_chunked(ser: serial.Serial, text: str, max_chunk: int = 180) -> None:
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    for line in text.split("\n"):
        if not line:
            continue
        for i in range(0, len(line), max_chunk):
            chunk = line[i : i + max_chunk]
            ser.write(f"@OUT {chunk}\n".encode("utf-8", errors="replace"))
            ser.flush()
            time.sleep(0.012)


def main() -> int:
    parser = argparse.ArgumentParser(description="Agent serial leve para PC alvo Linux")
    parser.add_argument("--port", "-p", help="Porta serial (ex.: /dev/ttyACM0)")
    parser.add_argument("--baud", "-b", type=int, default=115200)
    args = parser.parse_args()

    port = args.port or find_esp_port()
    if not port:
        print("Erro: porta serial do ESP32 não encontrada. Use --port /dev/ttyACM0.", file=sys.stderr)
        return 1

    ser = serial.Serial()
    ser.port = port
    ser.baudrate = args.baud
    ser.timeout = 0.5
    ser.dtr = False
    ser.rts = False
    ser.open()

    print(f"[UFC-Lab Agent] Conectado em {port} ({args.baud} baud). Aguardando comandos... (Ctrl+C para sair)")
    try:
        while True:
            raw = ser.readline()
            if not raw:
                continue
            line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
            if not line:
                continue

            if line == "@AGENT_PING":
                ser.write(b"@ACK AGENT_PONG\n")
                ser.flush()
                continue

            if line.startswith("@CMD "):
                cmd = line[5:]
                print(f"[EXEC] {cmd}")
                try:
                    proc = subprocess.run(
                        cmd,
                        shell=True,
                        stdout=subprocess.PIPE,
                        stderr=subprocess.STDOUT,
                        text=True,
                        errors="replace",
                        timeout=120,
                    )
                    if proc.stdout:
                        send_chunked(ser, proc.stdout)
                    exit_code = proc.returncode
                except subprocess.TimeoutExpired:
                    send_chunked(ser, "ERROR: comando excedeu timeout de 120s")
                    exit_code = 124
                except Exception as exc:
                    send_chunked(ser, f"ERROR: {exc}")
                    exit_code = 1

                ser.write(f"@END {exit_code}\n".encode("utf-8"))
                ser.flush()
                print(f"[DONE] exit={exit_code}")
    except KeyboardInterrupt:
        print("\n[UFC-Lab Agent] Encerrado.")
    finally:
        ser.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
