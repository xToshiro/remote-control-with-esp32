# ESP-NOW Remote Control Bridge (ESP32-C6 / ESP32-S3 SuperMini)

Ponte sem fio ponto-a-ponto (**ESP-NOW**, sem rede/roteador e sem login no PC alvo) para enviar comandos de manutenção do seu PC principal para um PC de laboratório (Windows ou Linux).

```text
[Seu PC (Antigravity)] --USB Serial--> [ESP32 HOST] ~~~ESP-NOW~~~ [ESP32 TARGET] --USB--> [PC do Lab]
```

## Estrutura do projeto

Existem **dois projetos PlatformIO independentes** (um para C6 e outro para S3), e ambos usam o **mesmo protocolo**, o **mesmo CLI** e os **mesmos agents**:

- `firmware_c6/` — Projeto PlatformIO para **ESP32-C6 SuperMini** (ponte Serial ⇄ ESP-NOW ⇄ Serial)
  - Ambientes: `host`, `target`
- `firmware_s3/` — Projeto PlatformIO para **ESP32-S3 SuperMini** (TARGET com USB OTG composto: **HID Teclado + Serial CDC**)
  - Ambientes: `host`, `target`
- `host/bridge_cli.py` — CLI Python para controlar a ponte a partir do seu PC (`pyserial`).
- `target_agent/agent_windows.ps1` — Agent portátil em PowerShell puro (sem instalar Python no Windows alvo).
- `target_agent/agent_linux.py` — Agent portátil em Python para Linux alvo.

*(Você pode até misturar os dois: ex. `firmware_c6` no HOST e `firmware_s3` no TARGET, porque os dois falam o mesmo protocolo ESP-NOW!)*

---

## 1. Gravar o firmware (PlatformIO)

### Projeto ESP32-C6 SuperMini (`firmware_c6/`)
```powershell
cd firmware_c6
pio run -e host -t upload
pio run -e target -t upload
```

### Projeto ESP32-S3 SuperMini (`firmware_s3/`)
```powershell
cd firmware_s3
pio run -e host -t upload
pio run -e target -t upload
```

> **Dica (SuperMini):** se a porta não aparecer ou o upload falhar, segure `BOOT`, aperte `RESET` e solte `BOOT` para entrar em modo de gravação.

---

## 2. Parear e ativar criptografia ESP-NOW (recomendado)

Por padrão, `include/config.h` (em cada projeto) vem em modo broadcast (`FF:FF:FF:FF:FF:FF`, sem criptografia) para facilitar o teste inicial na bancada. Para travar só nas suas duas placas:

1. Descubra o MAC de cada placa:
   ```powershell
   py host/bridge_cli.py --port COMx mac
   ```
2. Cole os MACs em `HOST_PEER_MAC` e `TARGET_PEER_MAC` no `include/config.h` do(s) projeto(s) que você vai gravar.
3. Troque `ESPNOW_PMK` e `ESPNOW_LMK` por 16 bytes aleatórios e mude `USE_ENCRYPTION` para `1`.
4. Regrave as duas placas.

---

## 3. Como usar

### No PC principal (HOST)
```powershell
# Listar portas seriais
py host/bridge_cli.py list

# Testar o link sem fio ESP-NOW
py host/bridge_cli.py --port COM5 ping

# Ver info das duas placas (chip, MAC, suporte HID)
py host/bridge_cli.py --port COM5 info

# Executar comando no PC alvo (precisa do agent rodando no alvo)
py host/bridge_cli.py --port COM5 exec "hostname; ipconfig"

# Envolver comando PowerShell em Base64 (útil para evitar problemas de aspas)
py host/bridge_cli.py --port COM5 exec --b64-ps "Get-CimInstance Win32_OperatingSystem | Select Caption,Version"

# Sessão interativa
py host/bridge_cli.py --port COM5 interactive
```

### Somente com `firmware_s3` no TARGET (USB HID — funciona sem script no PC alvo!)
```powershell
# Abrir Executar no Windows
py host/bridge_cli.py --port COM5 key "WIN+R"

# Digitar comando e apertar Enter
py host/bridge_cli.py --port COM5 type "cmd" --enter

# Outras combinações úteis:
py host/bridge_cli.py --port COM5 key "CTRL+SHIFT+ESC"
py host/bridge_cli.py --port COM5 key "ALT+F4"
py host/bridge_cli.py --port COM5 key "ENTER"
```

> **Atenção ao teclado ABNT2:** a biblioteca padrão `USBHIDKeyboard` do Arduino assume layout **US-ANSI**. Em PCs com teclado **ABNT2**, símbolos como `/`, `\`, `:`, `;`, `-`, `ç` e acentos podem sair trocados no modo HID. Para comandos complexos no Windows/Linux, o melhor fluxo é usar o **modo HID** só para abrir o terminal/iniciar o agent portátil (ou digitar comandos simples), e depois enviar tudo pelo canal **Serial (`exec`)**, que trafega UTF-8 sem depender do layout de teclado.

### No PC do laboratório (TARGET) — Agent portátil

- **Windows 10/11 (PowerShell puro, zero instalação):**
  ```powershell
  powershell -ExecutionPolicy Bypass -File .\agent_windows.ps1
  # ou especificando a porta:
  powershell -ExecutionPolicy Bypass -File .\agent_windows.ps1 -Port COM6
  ```
- **Linux:**
  ```bash
  python3 agent_linux.py
  # ou especificando a porta:
  python3 agent_linux.py --port /dev/ttyACM0
  ```
