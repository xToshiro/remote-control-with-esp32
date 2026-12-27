#pragma once
// ARQUIVO GERADO AUTOMATICAMENTE por tools/embed_agents.py — NAO EDITE MANUALMENTE.
// Para atualizar, edite target_agent/agent_windows.ps1 ou target_agent/agent_linux.py
// e rode: py tools/embed_agents.py

static const char AGENT_WINDOWS_PS1[] = R"AGENT_WIN(﻿<#
.SYNOPSIS
    Agent leve e portátil para Windows (sem instalar Python, sem rede, sem login).
.DESCRIPTION
    Escuta a porta serial do ESP32 TARGET (C6 ou S3), executa comandos recebidos
    em "@CMD <comando>" e devolve stdout/stderr como "@OUT <linha>" + "@END <codigo>".
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\agent_windows.ps1
    powershell -ExecutionPolicy Bypass -File .\agent_windows.ps1 -Port COM6
#>
param(
    [string]$Port = "",
    [int]$Baud = 115200,
    [int]$MaxChunk = 180
)

$ErrorActionPreference = "Continue"

function Find-EspPort {
    $candidates = Get-CimInstance Win32_SerialPort -ErrorAction SilentlyContinue
    foreach ($c in $candidates) {
        if ($c.PNPDeviceID -match "VID_303A|VID_10C4|VID_1A86") {
            return $c.DeviceID
        }
    }
    $names = [System.IO.Ports.SerialPort]::GetPortNames()
    if ($names.Count -eq 1) {
        return $names[0]
    }
    return ""
}

function Send-ChunkedLines {
    param(
        [System.IO.Ports.SerialPort]$Serial,
        [string]$Text
    )
    $normalized = $Text -replace "`r`n", "`n" -replace "`r", "`n"
    foreach ($line in ($normalized -split "`n")) {
        if ($line.Length -eq 0) {
            continue
        }
        $pos = 0
        while ($pos -lt $line.Length) {
            $take = [Math]::Min($MaxChunk, $line.Length - $pos)
            $chunk = $line.Substring($pos, $take)
            $Serial.WriteLine("@OUT $chunk")
            $pos += $take
            Start-Sleep -Milliseconds 12
        }
    }
}

if ([string]::IsNullOrWhiteSpace($Port)) {
    $Port = Find-EspPort
}

if ([string]::IsNullOrWhiteSpace($Port)) {
    Write-Host "Erro: não encontrei a porta serial do ESP32. Informe com -Port COMx." -ForegroundColor Red
    Write-Host "Portas disponíveis: $([System.IO.Ports.SerialPort]::GetPortNames() -join ', ')"
    exit 1
}

$serial = New-Object System.IO.Ports.SerialPort $Port, $Baud, "None", 8, "One"
$serial.NewLine = "`n"
$serial.ReadTimeout = 500
$serial.DtrEnable = $false
$serial.RtsEnable = $false
$serial.Encoding = [System.Text.Encoding]::UTF8

try {
    $serial.Open()
    Write-Host "[UFC-Lab Agent] Conectado em $Port ($Baud baud). Aguardando comandos... (Ctrl+C para sair)" -ForegroundColor Green

    while ($true) {
        try {
            $line = $serial.ReadLine().TrimEnd("`r", "`n")
        } catch [System.TimeoutException] {
            continue
        }

        if ([string]::IsNullOrWhiteSpace($line)) {
            continue
        }

        if ($line -eq "@AGENT_PING") {
            $serial.WriteLine("@ACK AGENT_PONG")
            continue
        }

        if ($line.StartsWith("@CMD ")) {
            $cmd = $line.Substring(5)
            Write-Host "[EXEC] $cmd" -ForegroundColor Cyan

            $exitCode = 0
            try {
                $output = Invoke-Expression $cmd 2>&1 | Out-String
                if ($LASTEXITCODE -ne $null) {
                    $exitCode = [int]$LASTEXITCODE
                }
                if (-not [string]::IsNullOrEmpty($output)) {
                    Send-ChunkedLines -Serial $serial -Text $output
                }
            } catch {
                $exitCode = 1
                Send-ChunkedLines -Serial $serial -Text ("ERROR: " + $_.Exception.Message)
            }

            $serial.WriteLine("@END $exitCode")
            Write-Host "[DONE] exit=$exitCode" -ForegroundColor DarkGray
        }
    }
} finally {
    if ($serial -and $serial.IsOpen) {
        $serial.Close()
    }
    Write-Host "[UFC-Lab Agent] Desconectado."
}
)AGENT_WIN";

static const char AGENT_LINUX_PY[] = R"AGENT_LINUX(#!/usr/bin/env python3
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
)AGENT_LINUX";
