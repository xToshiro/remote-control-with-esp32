#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <ctype.h>

#include "config.h"
#include "protocol.h"
#include "embedded_agents.h"
#include "status_led.h"

static StatusLed g_led;

#if HAS_USB_HID
  #include "USB.h"
  #include "USBCDC.h"
  #include "USBHIDKeyboard.h"
  static USBCDC USBSerial;
  static USBHIDKeyboard Keyboard;
  #define BridgeSerial USBSerial
#else
  #define BridgeSerial Serial
#endif

static uint8_t g_peerMac[6];
static uint16_t g_msgId = 1;
static unsigned long g_lastPeerSeenMs = 0;
static bool g_peerEverSeen = false;
static const unsigned long LINK_TIMEOUT_MS = 5500;
static QueueHandle_t g_rxQueue = nullptr;
static ReassemblyBuffer g_reasm;

static char g_lineBuf[MAX_SERIAL_LINE + 1];
static size_t g_lineLen = 0;

struct RxItem {
    uint8_t srcMac[6];
    uint16_t len;
    uint8_t data[sizeof(BridgePacket)];
};

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
static void onEspNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
    if (!info || !data || len <= 0 || len > (int)sizeof(BridgePacket)) return;
    RxItem item;
    memcpy(item.srcMac, info->src_addr, 6);
    item.len = (uint16_t)len;
    memcpy(item.data, data, len);
    xQueueSend(g_rxQueue, &item, 0);
}
#else
static void onEspNowRecv(const uint8_t *mac, const uint8_t *data, int len) {
    if (!mac || !data || len <= 0 || len > (int)sizeof(BridgePacket)) return;
    RxItem item;
    memcpy(item.srcMac, mac, 6);
    item.len = (uint16_t)len;
    memcpy(item.data, data, len);
    xQueueSend(g_rxQueue, &item, 0);
}
#endif

static bool initEspNow() {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.disconnect();
    delay(50);

    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
    esp_wifi_set_promiscuous(false);

    if (esp_now_init() != ESP_OK) {
        return false;
    }

    esp_now_register_recv_cb(onEspNowRecv);

    memcpy(g_peerMac, HOST_PEER_MAC, 6);

    esp_now_peer_info_t peerInfo;
    memset(&peerInfo, 0, sizeof(peerInfo));
    memcpy(peerInfo.peer_addr, g_peerMac, 6);
    peerInfo.channel = 0; // usa o canal atual definido acima
    peerInfo.ifidx = WIFI_IF_STA;
    peerInfo.encrypt = false;

#if USE_ENCRYPTION
    if (!isBroadcastMac(g_peerMac)) {
        if (esp_now_set_pmk(ESPNOW_PMK) != ESP_OK) {
            return false;
        }
        peerInfo.encrypt = true;
        memcpy(peerInfo.lmk, ESPNOW_LMK, 16);
    }
#endif

    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        return false;
    }
    return true;
}

static void sendReply(uint8_t type, const char *text) {
    size_t len = text ? strlen(text) : 0;
    if (espNowSendMessage(g_peerMac, type, FLAG_NONE, g_msgId++,
                          reinterpret_cast<const uint8_t *>(text), len)) {
        g_led.blinkActivity();
    }
}

#if HAS_USB_HID
static bool pressNamedToken(const char *rawToken) {
    char tok[24];
    size_t n = 0;
    while (rawToken[n] && n < sizeof(tok) - 1) {
        tok[n] = (char)toupper((unsigned char)rawToken[n]);
        n++;
    }
    tok[n] = '\0';

    if (strcmp(tok, "CTRL") == 0 || strcmp(tok, "CONTROL") == 0) {
        Keyboard.press(KEY_LEFT_CTRL); return true;
    }
    if (strcmp(tok, "SHIFT") == 0) {
        Keyboard.press(KEY_LEFT_SHIFT); return true;
    }
    if (strcmp(tok, "ALT") == 0) {
        Keyboard.press(KEY_LEFT_ALT); return true;
    }
    if (strcmp(tok, "WIN") == 0 || strcmp(tok, "GUI") == 0 ||
        strcmp(tok, "SUPER") == 0 || strcmp(tok, "META") == 0) {
        Keyboard.press(KEY_LEFT_GUI); return true;
    }
    if (strcmp(tok, "ENTER") == 0 || strcmp(tok, "RETURN") == 0) {
        Keyboard.press(KEY_RETURN); return true;
    }
    if (strcmp(tok, "ESC") == 0 || strcmp(tok, "ESCAPE") == 0) {
        Keyboard.press(KEY_ESC); return true;
    }
    if (strcmp(tok, "TAB") == 0) {
        Keyboard.press(KEY_TAB); return true;
    }
    if (strcmp(tok, "SPACE") == 0) {
        Keyboard.press(' '); return true;
    }
    if (strcmp(tok, "BACKSPACE") == 0 || strcmp(tok, "BS") == 0) {
        Keyboard.press(KEY_BACKSPACE); return true;
    }
    if (strcmp(tok, "DELETE") == 0 || strcmp(tok, "DEL") == 0) {
        Keyboard.press(KEY_DELETE); return true;
    }
    if (strcmp(tok, "UP") == 0)    { Keyboard.press(KEY_UP_ARROW); return true; }
    if (strcmp(tok, "DOWN") == 0)  { Keyboard.press(KEY_DOWN_ARROW); return true; }
    if (strcmp(tok, "LEFT") == 0)  { Keyboard.press(KEY_LEFT_ARROW); return true; }
    if (strcmp(tok, "RIGHT") == 0) { Keyboard.press(KEY_RIGHT_ARROW); return true; }
    if (strcmp(tok, "HOME") == 0)  { Keyboard.press(KEY_HOME); return true; }
    if (strcmp(tok, "END") == 0)   { Keyboard.press(KEY_END); return true; }
    if (strcmp(tok, "PGUP") == 0 || strcmp(tok, "PAGEUP") == 0) {
        Keyboard.press(KEY_PAGE_UP); return true;
    }
    if (strcmp(tok, "PGDN") == 0 || strcmp(tok, "PAGEDOWN") == 0) {
        Keyboard.press(KEY_PAGE_DOWN); return true;
    }
    if (strcmp(tok, "INS") == 0 || strcmp(tok, "INSERT") == 0) {
        Keyboard.press(KEY_INSERT); return true;
    }
    if (strcmp(tok, "CAPSLOCK") == 0) {
        Keyboard.press(KEY_CAPS_LOCK); return true;
    }
    if (tok[0] == 'F' && isdigit((unsigned char)tok[1])) {
        int fn = atoi(tok + 1);
        if (fn >= 1 && fn <= 12) {
            Keyboard.press((uint8_t)(KEY_F1 + (fn - 1)));
            return true;
        }
    }
    if (n == 1) {
        // Envia caractere simples em minúscula para respeitar modificadores (ex.: CTRL+c, WIN+r)
        Keyboard.press((uint8_t)tolower((unsigned char)rawToken[0]));
        return true;
    }
    return false;
}

static void handleHidKeyCombo(const char *combo) {
    char buf[128];
    strncpy(buf, combo, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    bool anyOk = false;
    char *savePtr = nullptr;
    char *tok = strtok_r(buf, "+", &savePtr);
    while (tok) {
        while (*tok == ' ') tok++;
        if (*tok != '\0') {
            if (pressNamedToken(tok)) {
                anyOk = true;
            }
        }
        tok = strtok_r(nullptr, "+", &savePtr);
    }

    delay(40);
    Keyboard.releaseAll();

    if (anyOk) {
        sendReply(PKT_ACK, "KEY_OK");
    } else {
        sendReply(PKT_ERR, "KEY_INVALID");
    }
}

static void handleHidType(const char *text, bool pressEnter) {
    // Digitação caractere a caractere com pequeno intervalo para não perder teclas em BIOS/Windows
    for (size_t i = 0; text[i] != '\0'; i++) {
        Keyboard.write((uint8_t)text[i]);
        delay(6);
    }
    if (pressEnter) {
        delay(20);
        Keyboard.press(KEY_RETURN);
        delay(30);
        Keyboard.releaseAll();
    }
    sendReply(PKT_ACK, pressEnter ? "TYPE_LN_OK" : "TYPE_OK");
}
#endif

static void processIncomingPackets() {
    RxItem item;
    while (xQueueReceive(g_rxQueue, &item, 0) == pdTRUE) {
        if (item.len < (sizeof(BridgePacket) - PROTO_MAX_PAYLOAD)) continue;
        BridgePacket pkt;
        memset(&pkt, 0, sizeof(pkt));
        memcpy(&pkt, item.data, item.len);

        if (!g_reasm.push(pkt)) continue;

        g_peerEverSeen = true;
        g_lastPeerSeenMs = millis();

        if (g_reasm.type == PKT_BEACON) {
            espNowSendMessage(g_peerMac, PKT_BEACON_ACK, FLAG_NONE, g_msgId++, nullptr, 0);
            continue; // Heartbeat silencioso: não pisca atividade
        }

        g_led.blinkActivity();
        const char *text = reinterpret_cast<const char *>(g_reasm.data);
        switch (g_reasm.type) {
            case PKT_PING: {
                char info[64];
                snprintf(info, sizeof(info), "board=%s hid=%d", BOARD_LABEL, HAS_USB_HID);
                sendReply(PKT_PONG, info);
                break;
            }
            case PKT_INFO_REQ: {
                uint8_t mac[6];
                char macStr[18];
                WiFi.macAddress(mac);
                formatMac(mac, macStr);
                char resp[96];
                snprintf(resp, sizeof(resp), "board=%s mac=%s hid=%d ch=%d",
                         BOARD_LABEL, macStr, HAS_USB_HID, ESPNOW_CHANNEL);
                sendReply(PKT_INFO_RESP, resp);
                break;
            }
            case PKT_EXEC:
                // Encaminha para o agent local (agent_windows.ps1 / agent_linux.py) pela USB Serial
                BridgeSerial.print("@CMD ");
                BridgeSerial.println(text);
                break;
            case PKT_RAW:
                BridgeSerial.println(text);
                break;
            case PKT_HID_TYPE:
#if HAS_USB_HID
                g_led.blinkActivity();
                handleHidType(text, (g_reasm.flags & FLAG_PRESS_ENTER) != 0);
#else
                sendReply(PKT_ERR, "NO_HID_SUPPORT");
#endif
                break;
            case PKT_HID_KEY:
#if HAS_USB_HID
                g_led.blinkActivity();
                handleHidKeyCombo(text);
#else
                sendReply(PKT_ERR, "NO_HID_SUPPORT");
#endif
                break;
            default:
                break;
        }
    }
}

static void dumpEmbeddedAgent(const char *script) {
    g_led.blinkActivity(120);
    const uint8_t *p = reinterpret_cast<const uint8_t *>(script);
    size_t remaining = strlen(script);
    while (remaining > 0) {
        size_t chunk = (remaining > 256) ? 256 : remaining;
        BridgeSerial.write(p, chunk);
        BridgeSerial.flush();
        p += chunk;
        remaining -= chunk;
        delay(2);
    }
    BridgeSerial.println("@EOF_AGENT");
    BridgeSerial.flush();
}

static void handleSerialLine(const char *line) {
    if (line[0] == '\0') return;

    if (strcmp(line, "@MAC") == 0) {
        uint8_t mac[6];
        char macStr[18];
        WiFi.macAddress(mac);
        formatMac(mac, macStr);
        BridgeSerial.print("@MAC ");
        BridgeSerial.println(macStr);
    } else if (strcmp(line, "@GET_WIN") == 0) {
        dumpEmbeddedAgent(AGENT_WINDOWS_PS1);
    } else if (strcmp(line, "@GET_LINUX") == 0) {
        dumpEmbeddedAgent(AGENT_LINUX_PY);
    } else if (strncmp(line, "@OUT ", 5) == 0) {
        sendReply(PKT_OUT, line + 5);
    } else if (strncmp(line, "@END ", 5) == 0) {
        sendReply(PKT_END, line + 5);
    } else if (strncmp(line, "@ERR ", 5) == 0) {
        sendReply(PKT_ERR, line + 5);
    } else if (strncmp(line, "@ACK ", 5) == 0) {
        sendReply(PKT_ACK, line + 5);
    } else {
        // Qualquer linha comum vinda da serial também é repassada como @OUT
        sendReply(PKT_OUT, line);
    }
}

static void processSerialInput() {
    while (BridgeSerial.available() > 0) {
        int c = BridgeSerial.read();
        if (c == '\r') continue;
        if (c == '\n') {
            g_lineBuf[g_lineLen] = '\0';
            handleSerialLine(g_lineBuf);
            g_lineLen = 0;
        } else if (g_lineLen < MAX_SERIAL_LINE) {
            g_lineBuf[g_lineLen++] = (char)c;
        }
    }
}

void setup() {
#if HAS_USB_HID
    USB.productName("UFC-Lab-Bridge-S3");
    USB.manufacturerName("Custom");
    BridgeSerial.begin(BRIDGE_BAUD_RATE);
    Keyboard.begin();
    USB.begin();
#else
    BridgeSerial.begin(BRIDGE_BAUD_RATE);
#endif
    g_led.setBoot();
    delay(400);

    g_rxQueue = xQueueCreate(24, sizeof(RxItem));
    if (!g_rxQueue || !initEspNow()) {
        g_led.setError();
        BridgeSerial.println("@ERR INIT_FAILED");
        while (true) delay(1000);
    }

    g_led.begin(0, 5, 0); // TARGET = verde bem fraco (pulsa enquanto procura o HOST)

    uint8_t mac[6];
    char macStr[18];
    WiFi.macAddress(mac);
    formatMac(mac, macStr);
    BridgeSerial.printf("@READY role=TARGET board=%s mac=%s hid=%d ch=%d\n",
                        BOARD_LABEL, macStr, HAS_USB_HID, ESPNOW_CHANNEL);
}

void loop() {
    processSerialInput();
    processIncomingPackets();
    bool connected = g_peerEverSeen && ((unsigned long)(millis() - g_lastPeerSeenMs) < LINK_TIMEOUT_MS);
    g_led.setConnected(connected);
    g_led.update();
    delay(1);
}
