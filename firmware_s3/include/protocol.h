#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <esp_now.h>
#include <esp_idf_version.h>
#include <WiFi.h>
#include "config.h"

// ============================================================
// PROTOCOLO BINÁRIO ESP-NOW (com fragmentação)
// ============================================================
// ESP-NOW aceita no máximo 250 bytes por pacote.
// Cabeçalho: 9 bytes | Payload: até 200 bytes | Total: 209 bytes.

#define PROTO_MAGIC       0xA5
#define PROTO_VERSION     0x01
#define PROTO_MAX_PAYLOAD 200

enum PacketType : uint8_t {
    PKT_PING      = 0x01,
    PKT_PONG      = 0x02,
    PKT_INFO_REQ   = 0x03,
    PKT_INFO_RESP  = 0x04,
    PKT_BEACON     = 0x05, // Heartbeat silencioso (HOST -> TARGET)
    PKT_BEACON_ACK = 0x06, // Resposta silenciosa (TARGET -> HOST)
    PKT_EXEC      = 0x10, // Comando pro agent local (PowerShell/Python)
    PKT_RAW       = 0x11, // Texto cru pro agent/serial do alvo
    PKT_HID_TYPE  = 0x20, // Digita texto via teclado USB HID (S3)
    PKT_HID_KEY   = 0x21, // Envia combinação de teclas via HID (S3)
    PKT_OUT       = 0x30, // Linha de stdout/stderr vinda do alvo
    PKT_END       = 0x31, // Fim de execução + código de saída
    PKT_ERR       = 0x32, // Mensagem de erro vinda do alvo
    PKT_ACK       = 0x33, // Confirmação simples (ex.: HID concluído)
};

enum PacketFlags : uint8_t {
    FLAG_NONE        = 0x00,
    FLAG_PRESS_ENTER = 0x01, // Para PKT_HID_TYPE: pressiona Enter ao final
};

struct __attribute__((packed)) BridgePacket {
    uint8_t  magic;
    uint8_t  version;
    uint8_t  type;
    uint8_t  flags;
    uint16_t msg_id;
    uint8_t  seq;
    uint8_t  total;
    uint8_t  len;
    uint8_t  payload[PROTO_MAX_PAYLOAD];
};

static inline bool isBroadcastMac(const uint8_t mac[6]) {
    for (int i = 0; i < 6; i++) {
        if (mac[i] != 0xFF) return false;
    }
    return true;
}

static inline void formatMac(const uint8_t mac[6], char out[18]) {
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

// Envia uma string/buffer dividindo automaticamente em fragmentos ESP-NOW.
static inline bool espNowSendMessage(
    const uint8_t peerMac[6],
    uint8_t type,
    uint8_t flags,
    uint16_t msgId,
    const uint8_t *data,
    size_t len
) {
    uint8_t total = (len == 0) ? 1 : (uint8_t)((len + PROTO_MAX_PAYLOAD - 1) / PROTO_MAX_PAYLOAD);
    if (total == 0) total = 1;

    for (uint8_t seq = 0; seq < total; seq++) {
        BridgePacket pkt;
        memset(&pkt, 0, sizeof(pkt));
        pkt.magic   = PROTO_MAGIC;
        pkt.version = PROTO_VERSION;
        pkt.type    = type;
        pkt.flags   = flags;
        pkt.msg_id  = msgId;
        pkt.seq     = seq;
        pkt.total   = total;

        size_t offset = (size_t)seq * PROTO_MAX_PAYLOAD;
        size_t chunk  = (len > offset) ? (len - offset) : 0;
        if (chunk > PROTO_MAX_PAYLOAD) chunk = PROTO_MAX_PAYLOAD;
        pkt.len = (uint8_t)chunk;

        if (chunk > 0 && data != nullptr) {
            memcpy(pkt.payload, data + offset, chunk);
        }

        size_t sendSize = sizeof(BridgePacket) - PROTO_MAX_PAYLOAD + pkt.len;
        esp_err_t res = esp_now_send(peerMac, reinterpret_cast<const uint8_t *>(&pkt), sendSize);
        if (res != ESP_OK) {
            return false;
        }
        if (total > 1) {
            delay(4); // pequeno espaçamento para não estourar a fila TX
        }
    }
    return true;
}

// Buffer simples para remontar mensagens fragmentadas no receptor.
struct ReassemblyBuffer {
    bool     active  = false;
    uint8_t  type    = 0;
    uint8_t  flags   = 0;
    uint16_t msg_id  = 0;
    uint8_t  expected_seq = 0;
    uint8_t  total   = 0;
    size_t   len     = 0;
    uint8_t  data[MAX_REASSEMBLY_LEN + 1];

    void reset() {
        active = false;
        expected_seq = 0;
        total = 0;
        len = 0;
    }

    // Retorna true quando a mensagem inteira está pronta em `data[0..len-1]` (null-terminated).
    bool push(const BridgePacket &pkt) {
        if (pkt.magic != PROTO_MAGIC || pkt.version != PROTO_VERSION) return false;
        if (pkt.total == 0 || pkt.seq >= pkt.total) return false;
        if (pkt.len > PROTO_MAX_PAYLOAD) return false;

        if (pkt.seq == 0) {
            active = true;
            type = pkt.type;
            flags = pkt.flags;
            msg_id = pkt.msg_id;
            expected_seq = 0;
            total = pkt.total;
            len = 0;
        }

        if (!active || pkt.msg_id != msg_id || pkt.type != type || pkt.seq != expected_seq) {
            reset();
            return false;
        }

        if (len + pkt.len > MAX_REASSEMBLY_LEN) {
            reset();
            return false;
        }

        if (pkt.len > 0) {
            memcpy(data + len, pkt.payload, pkt.len);
            len += pkt.len;
        }
        expected_seq++;

        if (expected_seq >= total) {
            data[len] = '\0';
            active = false;
            return true;
        }
        return false;
    }
};
