<#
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
