#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "config.h"
#include "protocol.h"
#include "status_led.h"

#define BridgeSerial Serial

static StatusLed g_led;

static uint8_t g_peerMac[6];
static uint16_t g_msgId = 1;
static unsigned long g_lastPingMs = 0;
static unsigned long g_lastBeaconTxMs = 0;
static unsigned long g_lastPeerSeenMs = 0;
static bool g_peerEverSeen = false;
static const unsigned long BEACON_INTERVAL_MS = 2000;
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

    memcpy(g_peerMac, TARGET_PEER_MAC, 6);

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

static void printMacInfo() {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char macStr[18];
    formatMac(mac, macStr);
    BridgeSerial.print("@MAC ");
    BridgeSerial.println(macStr);
}

static void printLocalInfo() {
    uint8_t mac[6];
    char macStr[18];
    char peerStr[18];
    WiFi.macAddress(mac);
    formatMac(mac, macStr);
    formatMac(g_peerMac, peerStr);
    BridgeSerial.printf("@HOST board=%s mac=%s peer=%s ch=%d enc=%d\n",
                        BOARD_LABEL, macStr, peerStr, ESPNOW_CHANNEL,
                        (USE_ENCRYPTION && !isBroadcastMac(g_peerMac)) ? 1 : 0);
}

static void sendPacketOrErr(uint8_t type, uint8_t flags, const char *payload) {
    size_t len = payload ? strlen(payload) : 0;
    if (!espNowSendMessage(g_peerMac, type, flags, g_msgId++,
                           reinterpret_cast<const uint8_t *>(payload), len)) {
        BridgeSerial.println("@ERR ESPNOW_SEND_FAILED");
    } else {
        g_led.blinkActivity();
    }
}

static void handleSerialLine(const char *line) {
    if (line[0] == '\0') return;

    if (strcmp(line, "@PING") == 0) {
        g_lastPingMs = millis();
        sendPacketOrErr(PKT_PING, FLAG_NONE, "PING");
    } else if (strcmp(line, "@MAC") == 0) {
        printMacInfo();
    } else if (strcmp(line, "@INFO") == 0) {
        printLocalInfo();
        sendPacketOrErr(PKT_INFO_REQ, FLAG_NONE, "");
    } else if (strncmp(line, "@EXEC ", 6) == 0) {
        sendPacketOrErr(PKT_EXEC, FLAG_NONE, line + 6);
    } else if (strncmp(line, "@RAW ", 5) == 0) {
        sendPacketOrErr(PKT_RAW, FLAG_NONE, line + 5);
    } else if (strncmp(line, "@TYPE_LN ", 9) == 0) {
        sendPacketOrErr(PKT_HID_TYPE, FLAG_PRESS_ENTER, line + 9);
    } else if (strncmp(line, "@TYPE ", 6) == 0) {
        sendPacketOrErr(PKT_HID_TYPE, FLAG_NONE, line + 6);
    } else if (strncmp(line, "@KEY ", 5) == 0) {
        sendPacketOrErr(PKT_HID_KEY, FLAG_NONE, line + 5);
    } else {
        BridgeSerial.print("@ERR UNKNOWN_CMD ");
        BridgeSerial.println(line);
    }
}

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

        if (g_reasm.type == PKT_BEACON_ACK) {
            continue; // Heartbeat silencioso: não pisca atividade nem imprime na serial
        }

        g_led.blinkActivity();
        const char *text = reinterpret_cast<const char *>(g_reasm.data);
        switch (g_reasm.type) {
            case PKT_PONG: {
                unsigned long rtt = (g_lastPingMs > 0) ? (millis() - g_lastPingMs) : 0;
                char srcStr[18];
                formatMac(item.srcMac, srcStr);
                BridgeSerial.printf("@PONG from=%s rtt_ms=%lu info=%s\n", srcStr, rtt, text);
                break;
            }
            case PKT_INFO_RESP:
                BridgeSerial.print("@TARGET ");
                BridgeSerial.println(text);
                break;
            case PKT_OUT:
                BridgeSerial.print("@OUT ");
                BridgeSerial.println(text);
                break;
            case PKT_END:
                BridgeSerial.print("@END ");
                BridgeSerial.println(text);
                break;
            case PKT_ERR:
                BridgeSerial.print("@ERR ");
                BridgeSerial.println(text);
                break;
            case PKT_ACK:
                BridgeSerial.print("@ACK ");
                BridgeSerial.println(text);
                break;
            default:
                break;
        }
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
    BridgeSerial.begin(BRIDGE_BAUD_RATE);
    g_led.setBoot();
    delay(400);

    g_rxQueue = xQueueCreate(24, sizeof(RxItem));
    if (!g_rxQueue || !initEspNow()) {
        g_led.setError();
        BridgeSerial.println("@ERR INIT_FAILED");
        while (true) delay(1000);
    }

    g_led.begin(0, 0, 5); // HOST = azul bem fraco (pulsa enquanto procura o TARGET)

    uint8_t mac[6];
    char macStr[18];
    WiFi.macAddress(mac);
    formatMac(mac, macStr);
    BridgeSerial.printf("@READY role=HOST board=%s mac=%s ch=%d\n",
                        BOARD_LABEL, macStr, ESPNOW_CHANNEL);
}

static void updateBeacon() {
    unsigned long now = millis();
    if ((unsigned long)(now - g_lastBeaconTxMs) >= BEACON_INTERVAL_MS) {
        g_lastBeaconTxMs = now;
        espNowSendMessage(g_peerMac, PKT_BEACON, FLAG_NONE, g_msgId++, nullptr, 0);
    }
    bool connected = g_peerEverSeen && ((unsigned long)(now - g_lastPeerSeenMs) < LINK_TIMEOUT_MS);
    g_led.setConnected(connected);
}

void loop() {
    processSerialInput();
    processIncomingPackets();
    updateBeacon();
    g_led.update();
    delay(1);
}
