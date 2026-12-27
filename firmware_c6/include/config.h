#pragma once
#include <stdint.h>

// ============================================================
// CONFIGURAÇÃO DE PAREAMENTO ESP-NOW
// ============================================================
// Passo 1: Grave o firmware e rode @MAC na serial de cada placa.
// Passo 2: Cole o MAC real de cada placa abaixo.
// Passo 3: Mude USE_ENCRYPTION para 1 para ativar criptografia.
//
// Enquanto estiver com FF:FF:FF:FF:FF:FF (broadcast), funciona
// para teste rápido na bancada, mas SEM criptografia.

#define USE_ENCRYPTION 0

// Canal Wi-Fi fixo (1..13) — ambos os lados DEVEM usar o mesmo canal.
#define ESPNOW_CHANNEL 1

// MAC da placa HOST (conectada ao seu PC)
static const uint8_t HOST_PEER_MAC[6] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
};

// MAC da placa TARGET (conectada ao PC do laboratório)
static const uint8_t TARGET_PEER_MAC[6] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
};

// Chaves de 16 bytes (usadas somente se USE_ENCRYPTION == 1).
// TROQUE por valores aleatórios seus antes de usar em produção!
static const uint8_t ESPNOW_PMK[16] = {
    'U','F','C','_','L','A','B','_','P','M','K','_','2','0','2','6'
};
static const uint8_t ESPNOW_LMK[16] = {
    'U','F','C','_','L','A','B','_','L','M','K','_','2','0','2','6'
};

// ============================================================
// PARÂMETROS DE BUFFER E SERIAL
// ============================================================
#define BRIDGE_BAUD_RATE    115200
#define MAX_SERIAL_LINE     2048
#define MAX_REASSEMBLY_LEN  2048
