# RC Avionics

https://github.com/user-attachments/assets/fbffd82b-b1e2-492d-a003-9c14ae281c42

<img width="440" alt="Remote: Nucleo on the breadboard" src="https://github.com/user-attachments/assets/341cf253-f78a-4512-8c74-1143c5a6a59d" />

<img width="550" alt="Plane: Black Pill on the perfboard" src="https://github.com/user-attachments/assets/832a784b-45a8-49b0-bd77-ac2ed5d4ab64" />

## Overview

Avionics for an RC plane, built from scratch. Two STM32 boards run bare-metal firmware: no HAL, every peripheral and device driver is written directly on the registers.

- **Remote:** STM32F446 Nucleo with joysticks, a throttle pot and an LCD.
- **Plane:** STM32F411 Black Pill with an IMU, a barometer and a GPS.
- **Command link (remote → plane):** nRF24L01+ at 2.4 GHz.
- **Telemetry link (plane → remote):** CC1101 at 434 MHz.
- **Ground station:** the remote sends every telemetry packet over USB to a Raspberry Pi 5, which serves a live web PFD (primary flight display) with a map.

## How it works

One command and one telemetry packet, step by step:

1. The Nucleo reads the joystick and the pot with the ADC, 50 times per second.
2. It packs them into a command packet and sends it over the nRF24. The nRF24 on the plane answers with an automatic ACK, so the remote knows the command arrived.
3. The Black Pill reads the command and sets the servo PWM signals.
4. Ten times per second the Black Pill reads the MPU6050, the BMP280 and the latest GPS data, packs them into a telemetry packet and sends it over the CC1101.
5. The Nucleo receives the packet, shows the values on its LCD and forwards the packet over USB.
6. The Raspberry Pi checks the packet, decodes it and shows it in the browser: artificial horizon, altitude, speed, course and the map.

If the plane gets no command for 0.5 s, it centers the servos (failsafe).

## Video

Joystick input drives the servo on the plane through the 2.4 GHz command link. Tilting the plane box moves the artificial horizon on the iPad in real time: MPU6050 → Black Pill → CC1101 → Nucleo → USB → Raspberry Pi → browser. The remote LCD shows the same telemetry, and the map shows the GPS fix with reduced precision (privacy mode).

There is no cable between the plane and the remote. End-to-end latency is dominated by the 10 Hz telemetry rate. Only one servo is connected in the video; the second one broke.

## Remote and ground station

- **STM32F446 Nucleo:** 50 Hz control loop on a TIM5 microsecond timebase. Reads the joystick and the pot with ADC1, sends a 7-byte command over the nRF24 and checks its auto-ACK (TX_DS) to report command-link status.
- **Shared SPI1 bus (4 MHz)** for the ILI9341 LCD, the nRF24 and the CC1101, with a separate chip select for each.
- **2.8" ILI9341 LCD:** link status for both directions (CMD from nRF24 ACKs, TEL from a 0.5 s packet timeout), attitude, altitude, temperature, GPS (masked), speed and course. One line is redrawn per loop iteration, so drawing never blocks the radios.
- **USB to the Pi:** each telemetry packet is forwarded on USART2 through the ST-Link virtual COM port at 115200 baud, framed as `AA 55 | 20 bytes | XOR`.
- **Raspberry Pi 5:** a Python thread reads the serial port, resynchronizes on `AA 55`, verifies the checksum and unpacks the frame with `struct`. Flask serves the page and a JSON endpoint that the page polls at 10 Hz.

## Plane electronics

- **STM32F411 Black Pill:** flight computer, 10 Hz sensor and telemetry cycle.
- **MPU6050** (I2C1, 0x68): roll and pitch from the accelerometer (gyro fusion is the next step).
- **BMP280** (I2C1, 0x76): Bosch compensation formulas implemented from the datasheet; relative altitude against a ground reference taken after the IIR filter settles.
- **NEO-6M GPS** (USART2 RX interrupt): NMEA RMC parser for position, speed and course.
- **CC1101:** 434.4 MHz, GFSK 38.4 kbps, ±20.6 kHz deviation, fixed-length packets with hardware CRC.
- **nRF24L01+:** channel 80 (2480 MHz), hardware CRC and auto-ACK.
- **Servos** on TIM3 PWM (50 Hz, 1000–2000 µs), powered from a separate 5 V rail (see below).

## Problems I ran into

Most of the problems in this project were wiring problems: loose jumpers, long wires, shared power. This is why I moved to PCBs.

**Servo current resetting the nRF24.** When a servo starts moving it draws a short current spike. On a shared supply this dropped the voltage enough to reset the nRF24, and the command link was lost. The fix:

- The servos take 5 V from a Seeed XIAO ESP32-S3, powered from its own USB port on the power bank, not from the Black Pill.
- The servo rail has 4 × 100 µF electrolytic capacitors in parallel (~400 µF) for the large dips, and a 100 nF ceramic for fast noise from the motor.
- All grounds are connected.

## PCBs

Both boards are ordered from JLCPCB. I'm waiting for them to arrive, then I'll assemble and test them.

<table>
  <tr>
    <td align="center"><img width="330" alt="Plane carrier PCB" src="pcb/blackpill_plane/blackpill.png" /></td>
    <td align="center"><img width="440" alt="Remote carrier PCB" src="pcb/nucleo_remote/nucleo_remote.png" /></td>
  </tr>
  <tr>
    <td align="center"><b>1. Plane carrier PCB</b> (my design)</td>
    <td align="center"><b>2. Remote carrier PCB</b></td>
  </tr>
</table>

### 1. Plane carrier PCB

The perfboard worked, but the wiring caused most of my problems, so I designed a carrier board for the plane in KiCad. It's a 2-layer board, made and SMD-assembled by JLCPCB. I solder the sockets and connectors myself.

What's on the board:

- **Sockets for every module:** Black Pill, MPU6050, BMP280, GPS, nRF24, CC1101 and the XIAO ESP32-S3. A broken module can be swapped without soldering.
- **Two power inputs:** USB-C (power bank) or a 3S LiPo.
- **Two separate 5 V rails,** one for the servos and one for the logic, each from its own buck module. Servo current spikes can't reset the radios again.
- **Own 3.3 V regulator** for the radios and sensors.
- **Battery voltage measurement** through a resistor divider on PA1.
- **Headers for 3 servos and the ESC.**
- **ESP32 wired to the Black Pill's UART, NRST and BOOT0,** for wireless flashing later.

The KiCad project and the files I sent to JLCPCB are in [`pcb/blackpill_plane/`](pcb/blackpill_plane/).

**Things to remember for this first version:**

- The buck modules are adjustable, so I have to set them to 5.0 V before connecting them.
- The ESP32 only gets power when the ESP_PWR jumper is on.
- The GPS gets its 5 V through the Black Pill, so it only works with the Black Pill plugged in.
- There's no capacitor right next to the nRF24 and CC1101 sockets. If the link drops, I'll add one by hand.
- At order time I swapped C3 for another part and fixed the C3 and U1 rotations in JLCPCB's tool. The KiCad files don't have these changes yet.

### 2. Remote carrier PCB

I wanted to see how well an AI can design a PCB today, so I gave Claude my pin map and the list of modules for the remote, and it designed this board. It's a simple board, but the result was good: it follows my pin map, passes the design rule check, and JLCPCB accepted it.

- **2-layer, 170 × 98 mm,** ground fill on both sides.
- **The Nucleo plugs in from below** through its two morpho headers (2 × 19). The Arduino headers are not used: the morpho headers carry the same pins.
- **Everything else plugs in on top:** the LCD, nRF24, CC1101, two joysticks and the throttle pot.
- **Capacitors:** 100 µF + 100 nF next to the radios and the LCD, and a 100 nF filter on each of the 5 analog inputs.

The KiCad project and the Gerbers I sent to JLCPCB are in [`pcb/nucleo_remote/`](pcb/nucleo_remote/).

**Things to remember:**

- JP1 on the board (LCD SDO → MISO) stays open.
- The LCD backlight is tied to 3.3 V, so its brightness can't be changed in software.
- Powered from a laptop's USB: Nucleo JP5 on U5V, Nucleo JP1 off. From a power bank: Nucleo JP1 on, because a power bank doesn't enumerate the ST-Link and the STM32 would stay off.

## Next steps

- **PCBs:** both ordered. Next: assembly and testing, then the code changes below.
- **Wireless programming (planned, not started):** the XIAO ESP32-S3 on the plane, connected to the Black Pill's USART1 (PA9/PA10), NRST and BOOT0, as a Wi-Fi bridge to flash and control the Black Pill. Today every update needs SWD cables to the Nucleo's ST-Link.
- **RF analysis with an RTL-SDR:** spectrum of both links, the ~50 kHz offset seen on the CC1101, signal strength against distance.
- **Gyro + accelerometer fusion** (complementary filter) for attitude.
- **A hardware watchdog** (IWDG).

## How I built it

My goal was to learn embedded systems by building a real project. I wrote the core of it myself, working from reference manuals, datasheets, user manuals, some YouTube videos and an AI assistant:


- **Peripheral drivers:** GPIO, SPI, I2C, UART, ADC and timers/PWM, directly on the registers.
- **Both main programs:** control loop, command and telemetry packets, failsafe, link status, screen layout, USB framing.
- **Hardware:** wiring, power, assembly, and all testing and debugging on the real boards.

Some parts were written with the help of an AI assistant (Claude): the BMP280, CC1101, nRF24, LCD and GPS drivers, the I2C timeouts and bus recovery, and the Raspberry Pi web page and server.

## Pin connections

These are the connections of the current breadboard and perfboard build (the one in the video).

**Nucleo F446RE (remote)**

| Function | Pin |
|---|---|
| SPI1 SCK / MISO / MOSI | PB3 / PB4 / PB5 (shared: LCD, nRF24, CC1101) |
| LCD CS / DC / RST | PB10 / PA9 / PA8 |
| nRF24 CSN / CE | PB12 / PC7 |
| CC1101 CSN | PA10 |
| Joystick X / Y | PA0 / PA1 (ADC1 ch0 / ch1) |
| Pot | PB0 (ADC1 ch8) |
| Button | PC2 (pull-up) |
| USART2 TX → ST-Link USB | PA2 |

**Black Pill F411CE (plane)**

| Function | Pin |
|---|---|
| SPI1 SCK / MISO / MOSI | PA5 / PA6 / PA7 (shared: nRF24, CC1101) |
| nRF24 CSN / CE | PA4 / PB0 |
| CC1101 CSN | PB12 |
| I2C1 SCL / SDA (MPU6050, BMP280) | PB8 / PB9 |
| GPS TX → USART2 RX | PA3 |
| Servo 1 / 2 (TIM3 CH1 / CH2) | PB4 / PB5 |
| LED | PC13 |

**Servo power rail**

| | |
|---|---|
| +5 V | XIAO ESP32-S3 5V pin → servo red wires, 4 × 100 µF + 100 nF |
| GND | XIAO GND, Black Pill GND, servo brown wires |
| Signal | servo orange wire → Black Pill PB4 / PB5 |

## Changes for the PCBs

The PCBs keep every pin above. The changes below are needed for the new boards and add what they make possible. They go into the repo after I test them on the real boards.

### What's new

- **Second joystick** on the remote, with its own push button.
- **Third servo and the ESC** on the plane.
- **Motor arming:** the motor can't start by accident.
- **Landscape LCD:** the LCD sits sideways on the remote board, so the screen layout changes.
- **Motor state on the screen:** ARMED or SAFE, sent back from the plane.

### New pins

**Nucleo (remote carrier PCB)**

| Function | Pin |
|---|---|
| Joystick 2 X / Y | PA4 / PC1 (ADC1 ch4 / ch11) |
| Button 2 | PC3 (pull-up) |
| Touch controller CS | PC8 (kept high) |
| Touch IRQ (not used yet) | PC6 |
| nRF24 IRQ (not used yet) | PB9 |
| CC1101 GDO0 (not used yet) | PB8 |

**Black Pill (plane carrier PCB)**

| Function | Pin |
|---|---|
| Servo 3 (TIM4 CH1) | PB6 |
| ESC (TIM3 CH4) | PB1 |
| nRF24 IRQ | PA15 |
| CC1101 GDO0 | PB3 |
| Battery voltage (divider) | PA1 |
| ESP32 TX / RX → USART1 RX / TX | PA10 / PA9 |
| ESP32 → NRST / BOOT0 | through R5 / R6 |

### Remote (Nucleo)

1. **Read the second joystick.** PA4 and PC1 are set as analog inputs and read on ADC1 channels 4 and 11, with the same 84-cycle sample time as the others. PC3 is an input with the internal pull-up; pressed = low.
2. **Keep the touch controller off the bus.** The LCD's touch controller shares SPI1. Its CS (PC8) is driven high before any SPI traffic. If it floats, the touch chip can answer on MISO and corrupt the radio data.
3. **Bigger command packet: 7 → 12 bytes.** The first 7 bytes stay the same, the new values are added at the end:

   | Byte | Value |
   |---|---|
   | 0–1 | joystick 1 X |
   | 2–3 | joystick 1 Y |
   | 4–5 | pot (throttle) |
   | 6 | button 1 |
   | 7–8 | joystick 2 X |
   | 9–10 | joystick 2 Y |
   | 11 | button 2 |

4. **Landscape screen.** The LCD direction register (MADCTL, 0x36) changes from 0x88 to 0xE8, so the screen becomes 320 × 240. The values are placed in two columns, with a separate line for the motor state:

   | Left | Right |
   |---|---|
   | CMD link | TEL link |
   | Roll | Pitch |
   | Altitude | Temperature |
   | Latitude (full width) | |
   | Longitude (full width) | |
   | Speed | Course |
   | Motor: ARMED / SAFE / --- (no telemetry) | |

### Plane (Black Pill)

1. **Two new PWM outputs.** Servo 3 on PB6 (TIM4 CH1) and the ESC on PB1 (TIM3 CH4), both 50 Hz like the other servos. Every ADC value (0–4095) is turned into a pulse of 1000–2000 µs:

   | Input | Output |
   |---|---|
   | Joystick 1 X | Servo 1 |
   | Joystick 1 Y | Servo 2 |
   | Joystick 2 X | Servo 3 |
   | Pot | ESC |
   | Joystick 2 Y | free for later |

2. **Motor arming.** A servo can only move a control surface, but a spinning propeller can hurt someone. So the ESC only follows the pot when the plane is armed:

   - **Arm:** press both joystick buttons at the same time while the pot is at idle.
   - **Disarm:** press both buttons again. This works at any throttle, so the motor can always be stopped.
   - The code reacts to the moment both buttons go down, not to holding them, so holding the buttons doesn't switch the state on and off.
   - At startup the plane is disarmed and the ESC gets 1000 µs (motor off). Most ESCs need this to start.
3. **Failsafe for the motor.** If no command arrives for 0.5 s, the servos still go to center (1500 µs), but the ESC goes to 1000 µs (motor off, not half throttle) and the plane disarms. To run the motor again, the pilot has to arm it again.
4. **Bigger telemetry packet: 20 → 21 bytes.** The arming state is added as the last byte, so the remote can show it:

   | Byte | Value | Unit |
   |---|---|---|
   | 0–1 | roll | 0.1° |
   | 2–3 | pitch | 0.1° |
   | 4–5 | altitude | 0.1 m |
   | 6–7 | temperature | 0.1 °C |
   | 8–11 | latitude | NMEA ddmm.mmmmm × 10⁵ |
   | 12–15 | longitude | NMEA dddmm.mmmmm × 10⁵ |
   | 16–17 | speed | 0.1 km/h |
   | 18–19 | course | 0.1° |
   | 20 | armed | 0 / 1 |

### Ground station

The USB frame becomes `AA 55 | 21 bytes | XOR`. The Python reader reads 22 bytes after `AA 55` instead of 21, checks the XOR over the first 21, and unpacks them with `'<hhhhiihhB'`. The last value is the arming state.

**All three sides must change together.** The nRF24 and the CC1101 use fixed packet lengths. If one side expects 7 bytes and the other sends 12, the packets are dropped and the link shows LOST.
