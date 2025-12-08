#!/usr/bin/python3

import RPi.GPIO as GPIO
import time
import random

TWINKLE_PERIOD = 0.15
TWINKLE_BASE_LEVEL = 20
TWINKLE_AMPLITUDE = 10

STAR_CIRCUIT_PINS = [11, 12]
FIX_CIRCUIT_PIN = 15

class StarCircuit:
    pwm = None

    def __init__(self, pin):
        self.pin = pin
        self.setup()

    def setup(self):
        GPIO.setmode(GPIO.BOARD)
        GPIO.setup(self.pin, GPIO.OUT)
        GPIO.output(self.pin, GPIO.LOW)

        self.pwm = GPIO.PWM(self.pin, 500)
        self.pwm.start(0)

    def cycle(self):
        dc = TWINKLE_BASE_LEVEL + TWINKLE_AMPLITUDE * random.random()
        self.pwm.ChangeDutyCycle(dc)

    def stop(self):
        self.pwm.stop()

    

if __name__ == '__main__':
    print ('Start')
    star_circuits = [StarCircuit(pin) for pin in STAR_CIRCUIT_PINS]
    GPIO.setup(FIX_CIRCUIT_PIN, GPIO.OUT)

    try:
        GPIO.output(FIX_CIRCUIT_PIN, True)

        while True:
            for sc in star_circuits:
                sc.cycle()
            time.sleep(TWINKLE_PERIOD)

    except KeyboardInterrupt:
        GPIO.output(FIX_CIRCUIT_PIN, False)

        for sc in star_circuits:
            sc.stop()
        GPIO.cleanup()