#pragma once

#include <array>
#include <chrono>
#include <iostream>
#include <random>

#ifndef MOCK_GPIO
#include <lgpio.h>
#endif

/**
 * Controlador de las luces del Belén (transcripción de belen.py a C++).
 *
 * Mapeo de pines físicos (GPIO.BOARD en belen.py) a numeración BCM (lgpio):
 *   - BOARD 11 -> BCM 17 (Circuito de estrellas 1, PWM 500 Hz)
 *   - BOARD 12 -> BCM 18 (Circuito de estrellas 2, PWM 500 Hz)
 *   - BOARD 15 -> BCM 22 (Circuito fijo, salida digital ON/OFF)
 */
class BelenLights {
public:
    static constexpr std::chrono::milliseconds TWINKLE_PERIOD{150};
    static constexpr float TWINKLE_BASE_LEVEL = 20.0f;
    static constexpr float TWINKLE_AMPLITUDE = 10.0f;
    static constexpr float PWM_FREQUENCY_HZ = 500.0f;

    static constexpr std::array<int, 2> STAR_CIRCUIT_PINS{17, 18};
    static constexpr int FIX_CIRCUIT_PIN = 22;

    BelenLights()
        : rng_(std::random_device{}()), dist_(0.0f, 1.0f) {}

    ~BelenLights() {
        stop();
    }

    BelenLights(const BelenLights&) = delete;
    BelenLights& operator=(const BelenLights&) = delete;

    bool start() {
        if (active_) return true;

#ifdef MOCK_GPIO
        std::cout << "[GPIO-MOCK] Inicializando chip GPIO (BCM estrellas: 17, 18 | fijo: 22)" << std::endl;
        std::cout << "[GPIO-MOCK] Pin fijo BCM " << FIX_CIRCUIT_PIN << " -> HIGH" << std::endl;
        active_ = true;
        return true;
#else
        // En Raspberry Pi OS moderno (Pi 3/4 y Pi 5 con kernel >= 6.6.45) el chip principal es 0.
        handle_ = lgGpiochipOpen(0);
        if (handle_ < 0) {
            std::cerr << "[GPIO] Error al abrir gpiochip0 (código " << handle_ << ")" << std::endl;
            return false;
        }

        for (int pin : STAR_CIRCUIT_PINS) {
            if (lgGpioClaimOutput(handle_, 0, pin, 0) < 0) {
                std::cerr << "[GPIO] Error al configurar pin PWM BCM " << pin << std::endl;
                cleanup_hw();
                return false;
            }
            lgTxPwm(handle_, pin, PWM_FREQUENCY_HZ, 0.0f, 0, 0);
        }

        if (lgGpioClaimOutput(handle_, 0, FIX_CIRCUIT_PIN, 0) < 0) {
            std::cerr << "[GPIO] Error al configurar pin fijo BCM " << FIX_CIRCUIT_PIN << std::endl;
            cleanup_hw();
            return false;
        }

        lgGpioWrite(handle_, FIX_CIRCUIT_PIN, 1);
        active_ = true;
        return true;
#endif
    }

    void step() {
        if (!active_) return;

        for (int pin : STAR_CIRCUIT_PINS) {
            float dc = TWINKLE_BASE_LEVEL + TWINKLE_AMPLITUDE * dist_(rng_);
#ifdef MOCK_GPIO
            (void)pin;
            (void)dc;
#else
            lgTxPwm(handle_, pin, PWM_FREQUENCY_HZ, dc, 0, 0);
#endif
        }
    }

    void stop() {
        if (!active_) return;

#ifdef MOCK_GPIO
        std::cout << "[GPIO-MOCK] Pin fijo BCM " << FIX_CIRCUIT_PIN << " -> LOW" << std::endl;
        std::cout << "[GPIO-MOCK] PWM detenido en pines BCM 17, 18 y GPIO liberado" << std::endl;
#else
        cleanup_hw();
#endif
        active_ = false;
    }

private:
#ifndef MOCK_GPIO
    void cleanup_hw() {
        if (handle_ < 0) return;

        lgGpioWrite(handle_, FIX_CIRCUIT_PIN, 0);
        lgGpioFree(handle_, FIX_CIRCUIT_PIN);

        for (int pin : STAR_CIRCUIT_PINS) {
            lgTxPwm(handle_, pin, 0.0f, 0.0f, 0, 0);
            lgGpioWrite(handle_, pin, 0);
            lgGpioFree(handle_, pin);
        }

        lgGpiochipClose(handle_);
        handle_ = -1;
    }

    int handle_ = -1;
#endif

    bool active_ = false;
    std::mt19937 rng_;
    std::uniform_real_distribution<float> dist_;
};
