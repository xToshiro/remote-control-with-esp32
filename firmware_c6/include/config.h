#pragma once
#include <stdint.h>

// ============================================================
// CONFIGURAÇÃO DE PAREAMENTO ESP-NOW
// ============================================================
// Para manter seus MACs reais e chaves FORA do Git:
//   1. Copie include/secrets.example.h para include/secrets.h
//   2. Preencha HOST_PEER_MAC, TARGET_PEER_MAC, PMK e LMK
//   3. Defina USE_ENCRYPTION 1
//
// O arquivo include/secrets.h está no .gitignore e nunca é commitado.

#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #define USE_ENCRYPTION 0
  #define ESPNOW_CHANNEL 1

  static const uint8_t HOST_PEER_MAC[6] = {
      0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
  };

  static const uint8_t TARGET_PEER_MAC[6] = {
      0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
  };

  static const uint8_t ESPNOW_PMK[16] = {
      'C','H','A','N','G','E','_','M','E','_','P','M','K','_','0','1'
  };
  static const uint8_t ESPNOW_LMK[16] = {
      'C','H','A','N','G','E','_','M','E','_','L','M','K','_','0','1'
  };
#endif

// ============================================================
// PARÂMETROS DE BUFFER E SERIAL
// ============================================================
#define BRIDGE_BAUD_RATE    115200
#define MAX_SERIAL_LINE     2048
#define MAX_REASSEMBLY_LEN  2048
