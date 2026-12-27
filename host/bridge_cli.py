#!/usr/bin/env python3
"""
CLI do PC principal (HOST) para controlar o ESP32 Bridge via USB Serial <-> ESP-NOW.

Exemplos:
  py host/bridge_cli.py list
  py host/bridge_cli.py --port COM5 mac
  py host/bridge_cli.py --port COM5 ping
  py host/bridge_cli.py --port COM5 info
  py host/bridge_cli.py --port COM5 exec "ipconfig"
  py host/bridge_cli.py --port COM5 type "dir" --enter
  py host/bridge_cli.py --port COM5 key "WIN+R"
  py host/bridge_cli.py --port COM5 interactive
"""

import argparse
import sys
import time
from typing import Optional

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    print("Erro: pyserial não encontrado. Instale com: py -m pip install pyserial", file=sys.stderr)
    sys.exit(2)


DEFAULT_BAUD = 115200
ESP_VIDS = {0x303A, 0x10C4, 0x1A86}  # Espressif native USB, CP210x, CH340/CH343


def list_ports() -> list:
    return list(serial.tools.list_ports.comports())


def detect_esp_port() -> Optional[str]:
    ports = list_ports()
    for p in ports:
        if p.vid in ESP_VIDS:
            return p.device
    for p in ports:
        desc = (p.description or "").lower()
        if any(k in desc for k in ("esp32", "espressif", "usb serial", "jtag", "cp210", "ch34")):
            return p.device
    return ports[0].device if len(ports) == 1 else None


def open_bridge(port: Optional[str], baud: int, wait_ready: float = 0.6) -> serial.Serial:
    target_port = port or detect_esp_port()
    if not target_port:
        print("Erro: nenhuma porta serial detectada. Use --port COMx ou rode 'list'.", file=sys.stderr)
        sys.exit(1)

    ser = serial.Serial()
    ser.port = target_port
    ser.baudrate = baud
    ser.timeout = 0.1
    # Evita reset desnecessário em algumas placas USB-Serial/JTAG
    ser.dtr = False
    ser.rts = False
    ser.open()

    time.sleep(wait_ready)
    # Limpa buffer inicial (@READY caso a placa tenha acabado de reiniciar)
    ser.reset_input_buffer()
    return ser


def send_line(ser: serial.Serial, line: str) -> None:
    ser.write((line + "\n").encode("utf-8", errors="replace"))
    ser.flush()


def read_lines_until(ser: serial.Serial, done_prefixes: tuple, timeout: float):
    deadline = time.monotonic() + timeout
    lines = []
    while time.monotonic() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        text = raw.decode("utf-8", errors="replace").rstrip("\r\n")
        if not text:
            continue
        lines.append(text)
        if text.startswith(done_prefixes):
            return text, lines
    return None, lines


def cmd_list(_args) -> int:
    ports = list_ports()
    if not ports:
        print("Nenhuma porta serial encontrada.")
        return 0
    for p in ports:
        vid_pid = f"{p.vid:04X}:{p.pid:04X}" if p.vid is not None and p.pid is not None else "----:----"
        marker = " [provável ESP32]" if p.vid in ESP_VIDS else ""
        print(f"{p.device:<12} {vid_pid}  {p.description}{marker}")
    return 0


def cmd_mac(args) -> int:
    with open_bridge(args.port, args.baud) as ser:
        send_line(ser, "@MAC")
        matched, _ = read_lines_until(ser, ("@MAC ", "@ERR "), args.timeout)
        if not matched:
            print("Erro: timeout aguardando @MAC", file=sys.stderr)
            return 1
        print(matched)
        return 0 if matched.startswith("@MAC ") else 1


def cmd_ping(args) -> int:
    with open_bridge(args.port, args.baud) as ser:
        send_line(ser, "@PING")
        matched, _ = read_lines_until(ser, ("@PONG ", "@ERR "), args.timeout)
        if not matched:
            print("Erro: timeout aguardando @PONG (verifique se o TARGET está ligado no mesmo canal)", file=sys.stderr)
            return 1
        print(matched)
        return 0 if matched.startswith("@PONG ") else 1


def cmd_info(args) -> int:
    with open_bridge(args.port, args.baud) as ser:
        send_line(ser, "@INFO")
        deadline = time.monotonic() + args.timeout
        got_host = False
        got_target = False
        while time.monotonic() < deadline and not (got_host and got_target):
            raw = ser.readline()
            if not raw:
                continue
            text = raw.decode("utf-8", errors="replace").rstrip("\r\n")
            if not text:
                continue
            print(text)
            if text.startswith("@HOST "):
                got_host = True
            elif text.startswith("@TARGET ") or text.startswith("@ERR "):
                got_target = True
        return 0 if got_host else 1


def cmd_exec(args) -> int:
    command = args.command
    if args.b64_ps:
        import base64
        encoded = base64.b64encode(command.encode("utf-16le")).decode("ascii")
        command = f"powershell -NoProfile -EncodedCommand {encoded}"

    with open_bridge(args.port, args.baud) as ser:
        send_line(ser, f"@EXEC {command}")
        deadline = time.monotonic() + args.timeout
        exit_code = None
        while time.monotonic() < deadline:
            raw = ser.readline()
            if not raw:
                continue
            text = raw.decode("utf-8", errors="replace").rstrip("\r\n")
            if not text:
                continue
            if text.startswith("@OUT "):
                print(text[5:])
                deadline = time.monotonic() + args.timeout  # renova timeout enquanto há saída
            elif text.startswith("@END "):
                code_str = text[5:].strip()
                try:
                    exit_code = int(code_str)
                except ValueError:
                    exit_code = 0
                break
            elif text.startswith("@ERR "):
                print(text, file=sys.stderr)
                return 1
            else:
                print(text)

        if exit_code is None:
            print("Erro: timeout aguardando @END do agent no PC alvo.", file=sys.stderr)
            return 124
        return exit_code


def cmd_type(args) -> int:
    text = args.text
    prefix = "@TYPE_LN " if args.enter else "@TYPE "
    with open_bridge(args.port, args.baud) as ser:
        send_line(ser, prefix + text)
        matched, _ = read_lines_until(ser, ("@ACK ", "@ERR "), args.timeout)
        if not matched:
            print("Erro: timeout aguardando confirmação HID", file=sys.stderr)
            return 1
        print(matched)
        return 0 if matched.startswith("@ACK ") else 1


def cmd_key(args) -> int:
    with open_bridge(args.port, args.baud) as ser:
        send_line(ser, f"@KEY {args.combo}")
        matched, _ = read_lines_until(ser, ("@ACK ", "@ERR "), args.timeout)
        if not matched:
            print("Erro: timeout aguardando confirmação HID", file=sys.stderr)
            return 1
        print(matched)
        return 0 if matched.startswith("@ACK ") else 1


def cmd_raw(args) -> int:
    with open_bridge(args.port, args.baud) as ser:
        send_line(ser, f"@RAW {args.text}")
        matched, lines = read_lines_until(ser, ("@END ", "@ERR ", "@ACK "), args.timeout)
        for line in lines:
            print(line)
        return 0 if matched and not matched.startswith("@ERR ") else 0


def cmd_interactive(args) -> int:
    with open_bridge(args.port, args.baud) as ser:
        print(f"Conectado em {ser.port}. Digite comandos shell (ou :ping, :info, :type TXT, :key WIN+R, :quit).")
        while True:
            try:
                user_in = input("lab> ").strip()
            except (EOFError, KeyboardInterrupt):
                print()
                break
            if not user_in:
                continue
            if user_in in (":q", ":quit", ":exit"):
                break
            if user_in == ":ping":
                send_line(ser, "@PING")
                matched, _ = read_lines_until(ser, ("@PONG ", "@ERR "), args.timeout)
                print(matched or "timeout")
            elif user_in == ":info":
                send_line(ser, "@INFO")
                deadline = time.monotonic() + 2.0
                while time.monotonic() < deadline:
                    raw = ser.readline()
                    if raw:
                        print(raw.decode("utf-8", errors="replace").rstrip("\r\n"))
            elif user_in.startswith(":type "):
                send_line(ser, "@TYPE_LN " + user_in[6:])
                matched, _ = read_lines_until(ser, ("@ACK ", "@ERR "), args.timeout)
                print(matched or "timeout")
            elif user_in.startswith(":key "):
                send_line(ser, "@KEY " + user_in[5:])
                matched, _ = read_lines_until(ser, ("@ACK ", "@ERR "), args.timeout)
                print(matched or "timeout")
            else:
                send_line(ser, "@EXEC " + user_in)
                deadline = time.monotonic() + args.timeout
                while time.monotonic() < deadline:
                    raw = ser.readline()
                    if not raw:
                        continue
                    text = raw.decode("utf-8", errors="replace").rstrip("\r\n")
                    if text.startswith("@OUT "):
                        print(text[5:])
                        deadline = time.monotonic() + args.timeout
                    elif text.startswith("@END "):
                        print(f"[exit={text[5:].strip()}]")
                        break
                    elif text.startswith("@ERR "):
                        print(text)
                        break
                    elif text:
                        print(text)
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="Controlador serial do ESP32 ESP-NOW Bridge")
    parser.add_argument("--port", "-p", help="Porta serial (ex.: COM5 ou /dev/ttyACM0)")
    parser.add_argument("--baud", "-b", type=int, default=DEFAULT_BAUD, help="Baud rate (padrão: 115200)")
    parser.add_argument("--timeout", "-t", type=float, default=15.0, help="Timeout em segundos (padrão: 15)")

    sub = parser.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list", help="Lista portas seriais disponíveis").set_defaults(func=cmd_list)
    sub.add_parser("mac", help="Mostra o MAC Wi-Fi da placa HOST").set_defaults(func=cmd_mac)
    sub.add_parser("ping", help="Testa o link ESP-NOW com a placa TARGET").set_defaults(func=cmd_ping)
    sub.add_parser("info", help="Mostra informações do HOST e do TARGET").set_defaults(func=cmd_info)

    p_exec = sub.add_parser("exec", help="Executa comando no PC alvo via agent serial")
    p_exec.add_argument("command", help="Comando a executar no PC alvo")
    p_exec.add_argument("--b64-ps", action="store_true", help="Envolve em powershell -EncodedCommand")
    p_exec.set_defaults(func=cmd_exec)

    p_type = sub.add_parser("type", help="Digita texto via teclado USB HID (somente TARGET ESP32-S3)")
    p_type.add_argument("text", help="Texto para digitar")
    p_type.add_argument("--enter", action="store_true", help="Pressiona Enter ao final")
    p_type.set_defaults(func=cmd_type)

    p_key = sub.add_parser("key", help="Envia tecla ou combinação via USB HID (ex.: WIN+R)")
    p_key.add_argument("combo", help="Combinação de teclas separada por +")
    p_key.set_defaults(func=cmd_key)

    p_raw = sub.add_parser("raw", help="Envia linha crua para a serial do alvo")
    p_raw.add_argument("text", help="Texto cru")
    p_raw.set_defaults(func=cmd_raw)

    sub.add_parser("interactive", help="Sessão interativa de comandos").set_defaults(func=cmd_interactive)
    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
