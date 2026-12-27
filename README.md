# ESP-NOW Remote Control Bridge (ESP32-C6 / ESP32-S3 SuperMini)

Ponte sem fio ponto-a-ponto (**ESP-NOW**, sem rede/roteador e sem login no PC alvo) para enviar comandos de manutenção do seu PC principal para um PC de laboratório (Windows ou Linux).

```text
[Seu PC (HOST CLI)] --USB Serial--> [ESP32 HOST] ~~~ESP-NOW (enc=1)~~~ [ESP32 TARGET] --USB--> [PC do Lab]
```

## Estrutura do projeto

Dois projetos PlatformIO independentes compartilham o mesmo protocolo, CLI e agents:

- `firmware_c6/` — **ESP32-C6 SuperMini** (ponte Serial ⇄ ESP-NOW ⇄ Serial)
  - Ambientes: `host`, `target`
- `firmware_s3/` — **ESP32-S3 SuperMini** (`target` com USB OTG composto: **HID Teclado + Serial CDC**)
  - Ambientes: `host`, `target`
- `host/bridge_cli.py` — CLI Python para controlar a ponte a partir do seu PC (`pyserial`).
- `target_agent/agent_windows.ps1` — Agent portátil em PowerShell puro (sem instalar Python no Windows alvo).
- `target_agent/agent_linux.py` — Agent portátil em Python para Linux alvo.
- `tools/embed_agents.py` — Empacota os dois agents em `include/embedded_agents.h` para ficarem gravados na flash da placa TARGET (`@GET_WIN` / `@GET_LINUX`).

*(Você pode misturar os chips: ex. `firmware_c6` no HOST e `firmware_s3` no TARGET, pois ambos usam o mesmo protocolo ESP-NOW.)*

---

## Indicadores de LED (ESP32-C6 SuperMini)

- **LED RGB (WS2812, `GPIO 8`):**
  - **Amarelo fraco:** inicializando.
  - **Pulso suave (beacon):** procurando o outro ESP32 (mais de `5,5 s` sem pacote/heartbeat).
  - **Luz fixa bem fraca (`5/255`):** conectado — **azul** no `HOST`, **verde** no `TARGET`. Não pisca no tráfego.
  - **Vermelho fraco:** erro de inicialização.
- **LED azul simples (`GPIO 15`, *active-HIGH*):**
  - Apagado em repouso (não pisca com o heartbeat silencioso a cada `2 s`).
  - Pisca rápido (`45 ms`) apenas quando há **tráfego real** de comandos/respostas (`120 ms` ao servir script da flash).
- **LED verde (`TP4054 CHRG`):** ligado ao carregador de bateria em hardware (não controlável por GPIO).

*(No `firmware_s3`, o pino do RGB padrão é `GPIO 48` e `ACTIVITY_LED_PIN` é opcional — configure em `include/status_led.h` se sua revisão da placa usar outro pino.)*

---

## 1. Gravar o firmware (PlatformIO)

### ESP32-C6 SuperMini (`firmware_c6/`)
```powershell
cd firmware_c6
pio run -e host -t upload --upload-port COMx
pio run -e target -t upload --upload-port COMy
```

### ESP32-S3 SuperMini (`firmware_s3/`)
```powershell
cd firmware_s3
pio run -e host -t upload --upload-port COMx
pio run -e target -t upload --upload-port COMy
```

> **Dica (SuperMini):** se a porta não aparecer ou o upload falhar, segure `BOOT`, aperte `RESET` e solte `BOOT` para entrar em modo de gravação.

---

## 2. Parear e ativar criptografia ESP-NOW (fora do Git)

Por padrão, sem `include/secrets.h`, o firmware roda em modo broadcast (`FF:FF:FF:FF:FF:FF`, sem criptografia) para teste rápido. Para parear só as suas duas placas com criptografia CCMP:

1. Descubra o MAC de cada placa:
   ```powershell
   py host/bridge_cli.py --port COMx mac
   ```
2. Copie `include/secrets.example.h` para `include/secrets.h` (arquivo **ignorado pelo Git** em `**/include/secrets.h`).
3. Preencha `HOST_PEER_MAC`, `TARGET_PEER_MAC`, gere duas chaves aleatórias de 16 bytes (`ESPNOW_PMK` e `ESPNOW_LMK`) e mantenha `USE_ENCRYPTION 1`.
4. Regrave as duas placas.

> **Gerar chaves aleatórias rápidas (Python):**
> ```powershell
> py -c "import secrets; f=lambda b:', '.join(f'0x{x:02X}' for x in b); print('PMK:', f(secrets.token_bytes(16))); print('LMK:', f(secrets.token_bytes(16)))"
> ```

---

## 3. Subir o agent no PC alvo (sem pendrive!)

Os scripts `agent_windows.ps1` e `agent_linux.py` já ficam embutidos na **flash** da placa TARGET e são servidos via `@GET_WIN` / `@GET_LINUX` (encerrando com `@EOF_AGENT`).

### Windows 10/11 (PowerShell puro)
```powershell
$p='COM6';$s=New-Object IO.Ports.SerialPort $p,115200;$s.NewLine="`n";$s.Encoding=[Text.Encoding]::UTF8;$s.ReadTimeout=3000;$s.Open();Start-Sleep -Milliseconds 300;$s.DiscardInBuffer();$s.WriteLine("@GET_WIN");$b=@();while(($l=$s.ReadLine().TrimEnd("`r")) -ne "@EOF_AGENT"){$b+=$l};$s.Close();($b -join "`n")|Set-Content "$env:TEMP\a.ps1" -Encoding UTF8;powershell -ExecutionPolicy Bypass -File "$env:TEMP\a.ps1" -Port $p
```
*(Troque `COM6` pela porta da placa no PC alvo.)*

### Linux
1. Se houver mais de uma porta `ttyACM*`, identifique a do ESP32:
   ```bash
   ls -l /dev/serial/by-id/
   ```
2. Puxe o agent direto da flash e execute (mantendo a porta aberta no fd `3` para não perder o início da resposta):
   ```bash
   stty -F /dev/ttyACM0 115200 raw -echo
   exec 3<>/dev/ttyACM0
   echo @GET_LINUX >&3
   sed -n '/@EOF_AGENT/q;p' <&3 > /tmp/a.py
   exec 3>&-
   python3 /tmp/a.py -p /dev/ttyACM0
   ```
   *(Troque `/dev/ttyACM0` pela porta certa, ex.: `/dev/ttyACM1`. Se precisar de permissão: `sudo` ou `sudo usermod -aG dialout $USER`. Se faltar `pyserial`: `sudo apt install python3-serial` ou `pip3 install pyserial`.)*

### Ou rodando manualmente de um pendrive
```powershell
# Windows
powershell -ExecutionPolicy Bypass -File .\agent_windows.ps1 -Port COM6
```
```bash
# Linux
python3 agent_linux.py --port /dev/ttyACM0
```

---

## 4. Comandos no PC principal (`host/bridge_cli.py`)

```powershell
# Listar portas seriais
py host/bridge_cli.py list

# Ler MAC Wi-Fi da placa conectada
py host/bridge_cli.py --port COM5 mac

# Testar link ESP-NOW (latência em ms)
py host/bridge_cli.py --port COM5 ping

# Ver status completo (chip, MAC, canal, enc=0/1, suporte HID)
py host/bridge_cli.py --port COM5 info

# Executar comando no PC alvo (Windows ou Linux)
py host/bridge_cli.py --port COM5 exec "hostname"

# Windows PowerShell em Base64 (evita conflitos de aspas)
py host/bridge_cli.py --port COM5 exec --b64-ps "Get-CimInstance Win32_OperatingSystem | Select-Object -ExpandProperty Caption"

# Sessão interativa
py host/bridge_cli.py --port COM5 interactive
```

### Dica: comandos Linux com aspas complexas via PowerShell (Base64)
```powershell
$cmd = @'
uname -a
free -h
df -h / /home
'@
$b64 = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($cmd))
py host/bridge_cli.py --port COM5 --timeout 20 exec "echo $b64 | base64 -d | bash"
```

### Múltiplos terminais independentes no Linux (`tmux`)
```bash
# Criar sessões
tmux new-session -d -s t1
tmux new-session -d -s t2

# Enviar comandos independentes
tmux send-keys -t t1 'watch -n 1 date' Enter
tmux send-keys -t t2 'free -h' Enter

# Ler a tela de cada sessão
tmux capture-pane -t t1 -p
tmux capture-pane -t t2 -p

# (Opcional) Abrir janela gráfica no monitor do Linux (sessão X11 :0)
DISPLAY=:0 nohup xfce4-terminal -e "tmux attach -t t1" >/dev/null 2>&1 &
```

### Somente com `firmware_s3` no TARGET (USB HID — funciona sem agent no alvo)
```powershell
py host/bridge_cli.py --port COM5 key "WIN+R"
py host/bridge_cli.py --port COM5 type "cmd" --enter
py host/bridge_cli.py --port COM5 key "CTRL+SHIFT+ESC"
py host/bridge_cli.py --port COM5 key "ALT+F4"
py host/bridge_cli.py --port COM5 key "ENTER"
```

> **Teclado ABNT2:** a biblioteca `USBHIDKeyboard` do Arduino assume layout **US-ANSI** por padrão (embora o `arduino-esp32 3.3.9` já inclua `KeyboardLayout_pt_BR`). Use o modo HID para abrir o terminal/bootstrap e o canal **Serial (`exec`)** para comandos longos com UTF-8.

---

## 5. Atualizar os scripts embutidos na flash

Sempre que editar `target_agent/agent_windows.ps1` ou `target_agent/agent_linux.py`, regenere o header antes de regravar o `target`:

```powershell
py tools/embed_agents.py
```
