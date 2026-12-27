# Shake powder transfer device

Moves meal-replacement shake powder from its foil bag into a blender cup without the mess. The bag is clamped at its
bottom, and a motorised screw auger feeds the powder out through a spout.

![Side view, cut in half](cad/pictures/Side%20cutaway.png)

This repo holds the software, and the design and print files in [`cad`](cad/README.md). The software uses [ESPHome](https://esphome.io) and works with or without Home Assistant.

**Status:** the parts are being test printed. The software compiles and the motor logic passes its simulated tests, but hasn't run on the real board yet.

## Hardware

- MKS DLC32 V2.1 board, with a TMC2209 driver in the X socket
- 17HS15-1704S stepper motor with an FLE42-05SW 5:1 gearbox
- Four mechanical endstops used as buttons

| Button | Socket | What it does |
|---|---|---|
| 1 | X endstop | One scoop |
| ▶ | Y endstop | Runs while held (60 seconds at most) |
| ◀ | Z endstop | Reverses while held (60 seconds at most) |
| ■ | Probe | Stops straight away |

## Files

- `powder-feeder.yaml`: ESPHome setup, including the buttons and settings page
- `powder_feeder.h`: motor code. The board sends its motor signals through a 74HC595 chip, which ESPHome's own stepper
  code can only drive slowly.
- `secrets.example.yaml`: template for your Wi-Fi details and passwords
- `cad/`: the design, print parts and hardware list
- `tests/motor-logic.test.js`: runs the motor logic against a simulated timer

## Set up

1. Copy `secrets.example.yaml` to `secrets.yaml` and fill it in. Git ignores that file.
2. With the motor and driver off the board, plug in USB and run `esphome run powder-feeder.yaml`.
3. Open `http://powder-feeder.local`, log in as `admin`, and check that each button shows ON only while pressed. If
   they're backwards, set `button_inverted` to `"false"`.
4. Set the driver's current before fitting the motor, then turn on "Motor allowed". It starts off.
5. Press "One turn (for checking)". If the auger doesn't make exactly one turn, correct `microsteps`. If it turns the
   wrong way, set `reverse_wiring` to `"true"`.
6. Weigh a scoop and adjust "Turns per scoop".

Always unplug the power before connecting or disconnecting the motor.

## Test

```
node tests/motor-logic.test.js
```
