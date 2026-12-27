#pragma once
#include <Arduino.h>

// ============================================================
// STATUS LED RGB (WS2812 integrado)
// ============================================================
// ESP32-C6 SuperMini: GPIO 8
// ESP32-S3 SuperMini: geralmente GPIO 48 (ou 21 em alguns clones)
// Usa rgbLedWrite() nativo do Arduino-ESP32 3.x (zero libs extras).

#ifndef RGB_LED_PIN
  #define RGB_LED_PIN 48
#endif

#ifndef ENABLE_RGB_LED
  #define ENABLE_RGB_LED 1
#endif

class StatusLed {
public:
    void begin(uint8_t idleR, uint8_t idleG, uint8_t idleB) {
        _idleR = idleR;
        _idleG = idleG;
        _idleB = idleB;
        setIdle();
    }

    void set(uint8_t r, uint8_t g, uint8_t b) {
#if ENABLE_RGB_LED
        rgbLedWrite(RGB_LED_PIN, r, g, b);
#endif
    }

    void setIdle() {
        _flashActive = false;
        set(_idleR, _idleG, _idleB);
    }

    void setBoot()  { _flashActive = false; set(25, 18, 0); }   // Amarelo fraco
    void setError() { _flashActive = false; set(40, 0, 0); }    // Vermelho

    void flash(uint8_t r, uint8_t g, uint8_t b, unsigned long durationMs = 90) {
        _flashActive = true;
        _flashUntil = millis() + durationMs;
        set(r, g, b);
    }

    void flashTx()    { flash(0, 35, 35, 90); }    // Ciano
    void flashRx()    { flash(30, 0, 35, 90); }    // Roxo
    void flashError() { flash(45, 0, 0, 200); }    // Vermelho rápido
    void flashDump()  { flash(35, 16, 0, 180); }   // Laranja (enviando script da flash)
    void flashHid()   { flash(28, 28, 28, 90); }   // Branco suave (HID)

    void update() {
        if (_flashActive && (long)(millis() - _flashUntil) >= 0) {
            setIdle();
        }
    }

private:
    uint8_t _idleR = 0;
    uint8_t _idleG = 0;
    uint8_t _idleB = 0;
    bool _flashActive = false;
    unsigned long _flashUntil = 0;
};
