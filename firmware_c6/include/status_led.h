#pragma once
#include <Arduino.h>

// ============================================================
// INDICADORES DE STATUS (ESP32-C6 SuperMini)
// ============================================================
// - RGB (WS2812, GPIO 8):
//     * Conectado: luz FIXA bem fraca na cor da placa (HOST=azul, TARGET=verde)
//     * Procurando (beacon): pulso suave ("respirando") na cor da placa
//     * Erro de init: vermelho fraco
// - LED azul simples (GPIO 15, active-HIGH):
//     * Pisca rápido quando há tráfego REAL de dados (não pisca no beacon).

#ifndef RGB_LED_PIN
  #define RGB_LED_PIN 8
#endif

#ifndef ENABLE_RGB_LED
  #define ENABLE_RGB_LED 1
#endif

#ifndef ACTIVITY_LED_PIN
  #define ACTIVITY_LED_PIN 15
#endif

#ifndef ACTIVITY_LED_ACTIVE_HIGH
  #define ACTIVITY_LED_ACTIVE_HIGH 1
#endif

class StatusLed {
public:
    void begin(uint8_t baseR, uint8_t baseG, uint8_t baseB) {
        _baseR = baseR;
        _baseG = baseG;
        _baseB = baseB;

#ifdef ACTIVITY_LED_PIN
        pinMode(ACTIVITY_LED_PIN, OUTPUT);
        writeActivity(false);
#endif
        _connected = false;
        _lastPulseStep = 255;
        applyBeacon(millis());
    }

    void setConnected(bool connected) {
        if (_connected == connected) return;
        _connected = connected;
        if (_connected) {
            setRgb(_baseR, _baseG, _baseB);
        } else {
            _lastPulseStep = 255;
            applyBeacon(millis());
        }
    }

    void setBoot() {
#ifdef ACTIVITY_LED_PIN
        pinMode(ACTIVITY_LED_PIN, OUTPUT);
        writeActivity(false);
#endif
        setRgb(10, 7, 0); // Amarelo bem fraco
    }

    void setError() {
        setRgb(20, 0, 0); // Vermelho fraco
    }

    void blinkActivity(unsigned long durationMs = 45) {
#ifdef ACTIVITY_LED_PIN
        _actActive = true;
        _actUntil = millis() + durationMs;
        writeActivity(true);
#else
        (void)durationMs;
#endif
    }

    void update() {
        unsigned long now = millis();

#ifdef ACTIVITY_LED_PIN
        if (_actActive && (long)(now - _actUntil) >= 0) {
            _actActive = false;
            writeActivity(false);
        }
#endif

        if (!_connected) {
            applyBeacon(now);
        }
    }

private:
    void setRgb(uint8_t r, uint8_t g, uint8_t b) {
#if ENABLE_RGB_LED
        rgbLedWrite(RGB_LED_PIN, r, g, b);
#else
        (void)r; (void)g; (void)b;
#endif
    }

    void writeActivity(bool on) {
#ifdef ACTIVITY_LED_PIN
        bool level = ACTIVITY_LED_ACTIVE_HIGH ? on : !on;
        digitalWrite(ACTIVITY_LED_PIN, level ? HIGH : LOW);
#else
        (void)on;
#endif
    }

    void applyBeacon(unsigned long now) {
        // Pulso triangular suave (ciclo de 1600 ms): sobe e desce de 0 até 2x brilho base
        uint32_t phase = now % 1600;
        uint8_t step = (phase < 800) ? (uint8_t)(phase / 50) : (uint8_t)((1600 - phase) / 50); // 0..16
        if (step == _lastPulseStep) return;
        _lastPulseStep = step;

        uint8_t r = (uint8_t)((uint16_t)_baseR * step / 8);
        uint8_t g = (uint8_t)((uint16_t)_baseG * step / 8);
        uint8_t b = (uint8_t)((uint16_t)_baseB * step / 8);
        setRgb(r, g, b);
    }

    uint8_t _baseR = 0;
    uint8_t _baseG = 0;
    uint8_t _baseB = 0;
    bool _connected = false;
    uint8_t _lastPulseStep = 255;
    bool _actActive = false;
    unsigned long _actUntil = 0;
};
