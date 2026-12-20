# RC Avionics with STM32

I wanted to understand what happens between moving a joystick and seeing a servo turn, so I built both ends of the radio link for my RC plane.

The remote uses a Nucleo F446RE and the receiver uses a Black Pill F411CE. I wrote the firmware in C using the STM32 registers directly. I can control three servos and read the sensor data on the remote's LCD without a Raspberry Pi.

**[Watch the 17-second servo test](#servo-test)** · [How it works](#how-it-works) · [Firmware](#firmware) · [Pin map](#pin-map) · [Radio packets](#radio-packets) · [PCB files](#pcb-design)

<a href="#servo-test"><img src="media/front_rc.jpeg" width="720" alt="Three servos on the left, the receiver above them and the remote with its LCD on the right"></a>

## Servo test

https://github.com/user-attachments/assets/5d7f5688-2446-49f7-bfdb-96fec2f8f3a9

In the video, I move one joystick axis at a time. Watch the three white servo arms on the left. Near the end, the display changes from `SAFE` to `ARMED` and back.

[Open the original MP4](https://raw.githubusercontent.com/MertGokbudak/rc-avionics/main/media/rc_pcb.mp4)

**This is a bench test.** The output to the motor controller (ESC) stays low on PB1, even when the screen says `ARMED`.

## How it works

The remote sends the stick positions over the nRF24L01+. The plane sends its sensor readings back over the CC1101. The LCD shows the status of each link separately.

```mermaid
flowchart LR
    J["Joysticks"] -->|ADC| R["Nucleo F446RE"]
    R -->|"nRF24L01+ · 50 Hz"| P["Black Pill F411CE"]
    P -->|PWM| S["Three servos"]
    M["Sensors and GPS"] --> P
    P -->|"CC1101 · 10 Hz"| R
    R -->|SPI| D["LCD"]
```

| Link | Radio setting | Packet | Target interval |
| --- | --- | --- | --- |
| Commands to the plane | nRF24L01+, channel 80, 2480 MHz | 12 bytes | 20 ms |
| Telemetry to the remote | CC1101, 434.4 MHz | 21 bytes | 100 ms |

`CMD` shows whether the radio on the plane acknowledged a command. `TEL` shows whether the remote has received a valid telemetry packet recently. I can check both without connecting a laptop.

## Controls

I use the left stick for one channel and the right stick for two. The labels in the last column match the bottom row of my screen.

| Stick movement | Nucleo input | Black Pill output | LCD |
| --- | --- | --- | --- |
| Right stick left and right | PA4, ADC1 channel 4 | Servo 1, PB4, TIM3 CH1 | `JOY2X` |
| Left stick up and down | PA1, ADC1 channel 1 | Servo 2, PB5, TIM3 CH2 | `JOY1Y` |
| Right stick up and down | PC1, ADC1 channel 11 | Servo 3, PB6, TIM4 CH1 | `JOY2Y` |

The LCD shows all three axes and the potentiometer as percentages. I left the X axis and button on the left stick disconnected. The right stick has a push button that I use to test the motor status.

### From the right stick to servo 1

Say the ADC reads `1024` on PA4. The remote shows 25% and puts `00 04` into bytes 7 and 8 of the command packet. The Black Pill puts those bytes back together and calculates the pulse width in microseconds.

```c
pwm_set(TIM3, 1, 1000 + joy2_x * 1000 / 4095);
```

For that reading, servo 1 gets a 1250 µs pulse on PB4 every 20 ms. The full range is 1000 to 2000 µs, with 1500 µs at the center.

## Firmware

I wrote the GPIO, SPI, I2C, UART, ADC and timer drivers in C. I used the STM32 reference manuals and the module datasheets while working on them.

### Remote

The [Nucleo main loop](nucleo_avionics/Core/Src/main.c) reads the controls, checks the previous command, sends a new packet and looks for incoming telemetry. I use TIM5 to time the loop.

The [ILI9341 LCD](nucleo_avionics/Core/Src/lcd.c) and both radios share SPI1. Each device has its own chip select. I keep the touch controller deselected because I only use the display. I draw the labels once, then update one part of the screen per loop.

### Plane

The [Black Pill main loop](black_pill_avionics/Core/Src/main.c) checks for commands and updates the servos. Every 100 ms it reads the sensors and sends a packet with the latest GPS data.

| Module | Connection | What I use it for |
| --- | --- | --- |
| MPU6050 | I2C1 | I calculate roll and pitch from the three accelerometer readings. |
| [BMP280](black_pill_avionics/Core/Src/bmp280.c) | I2C1 | I read temperature and use air pressure to estimate relative altitude. |
| [NEO-6M GPS](black_pill_avionics/Core/Src/gps.c) | USART2 at 9600 baud | I read position, speed and course from RMC messages. |

At startup, I let the pressure readings settle, then average up to 16 good samples. That gives me a reference for altitude at the spot where I powered up the board.

When I tilt the receiver board by hand, the angles change on the LCD. I use them for display only. The sticks control the servos directly.

## Pin map

These are the connections on my assembled boards. The pin names match the STM32 names in the code.

<details>
<summary><strong>Remote · NUCLEO-F446RE</strong></summary>

| Signal | Pin |
| --- | --- |
| SPI1 SCK / MISO / MOSI | PB3 / PB4 / PB5 |
| nRF24L01+ CSN / CE | PB12 / PC7 |
| CC1101 CSN | PA10 |
| ILI9341 CS / DC / RESET | PB10 / PA9 / PA8 |
| Touch controller CS | PC8, held high |
| Left joystick Y | PA1 |
| Right joystick X / Y | PA4 / PC1 |
| Right joystick button | PC3, internal pull-up |
| Potentiometer | PB0, ADC1 channel 8 |

</details>

<details>
<summary><strong>Plane · STM32F411CE Black Pill</strong></summary>

| Signal | Pin |
| --- | --- |
| SPI1 SCK / MISO / MOSI | PA5 / PA6 / PA7 |
| nRF24L01+ CSN / CE | PA4 / PB0 |
| CC1101 CSN | PB12 |
| I2C1 SCL / SDA for both sensors | PB8 / PB9 |
| GPS TX to USART2 RX | PA3 |
| Servo 1 / 2 / 3 | PB4 / PB5 / PB6 |
| ESC signal | PB1, held low |
| Onboard LED | PC13 |

</details>

## Radio packets

I use fixed packet sizes on both boards. Byte numbers start at zero. For values longer than one byte, I send the low byte first.

<details>
<summary><strong>Command packet · 12 bytes · nRF24L01+</strong></summary>

| Bytes | Field | Value in this build |
| --- | --- | --- |
| 0–1 | Left X | Fixed at 2048 |
| 2–3 | Left Y | 0–4095 |
| 4–5 | Throttle | Fixed at 0 |
| 6 | Left button | Fixed at 0 |
| 7–8 | Right X | 0–4095 |
| 9–10 | Right Y | 0–4095 |
| 11 | Right button | 0 released, 1 pressed, 2 software arm request |

I kept the unused fields so the byte positions stayed the same. The remote uses the pot reading for the display and the software arm check. The throttle field stays at zero.

[Transmitter driver](nucleo_avionics/Core/Src/nrf24.c) · [Receiver driver](black_pill_avionics/Core/Src/nrf24.c)

</details>

<details>
<summary><strong>Telemetry packet · 21 bytes · CC1101</strong></summary>

| Bytes | Field | Unit or format |
| --- | --- | --- |
| 0–1 | Roll | 0.1° |
| 2–3 | Pitch | 0.1° |
| 4–5 | Relative altitude | 0.1 m |
| 6–7 | Temperature | 0.1 °C |
| 8–11 | Latitude | RMC latitude digits |
| 12–15 | Longitude | RMC longitude digits |
| 16–17 | Ground speed | 0.1 km/h |
| 18–19 | Course | 0.1° |
| 20 | Software arm state | 0 for SAFE, 1 for ARMED |

The GPS parser keeps the digits from the RMC position fields and skips the decimal point. The packet leaves out the N/S and E/W letters. The `PRIVATE` setting hides the last five digits on the LCD only.

[Transmitter driver](black_pill_avionics/Core/Src/cc1101.c) · [Receiver driver](nucleo_avionics/Core/Src/cc1101.c)

</details>

## PCB design

Loose jumper wires caused a lot of problems on my first build. I wanted to keep using the same modules, so I moved them onto two carrier boards.

| [Remote PCB](pcb/nucleo_remote/) | [Plane PCB](pcb/blackpill_plane/) |
| :---: | :---: |
| <img src="pcb/nucleo_remote/nucleo_remote.png" width="425" alt="Remote PCB layout with the display between the radios"> | <img src="pcb/blackpill_plane/blackpill.png" width="220" alt="Plane PCB layout with the Black Pill in the middle"> |
| [Schematic](pcb/nucleo_remote/nucleo_remote.kicad_sch) · [Layout](pcb/nucleo_remote/nucleo_remote.kicad_pcb) | [Schematic](pcb/blackpill_plane/blackpill.kicad_sch) · [Layout](pcb/blackpill_plane/blackpill.kicad_pcb) |

I designed the plane board in KiCad. For the remote, I picked the parts and assigned the pins, then used an AI assistant to design the PCB. I also used AI for help with some drivers and debugging. I soldered and tested both boards myself.

![Underside of the plane board on the left and the remote with the Nucleo on the right](media/bottom_rc.jpeg)

### Why the right stick only worked up and down

At first I thought I had a bad servo. I swapped the servos and tried two different joysticks. The same channel still had the problem.

In STM32CubeIDE, `joy2_x` moved around a little even with the joystick unplugged. A continuity test showed that the X output had no connection to PA4. The pin names confused me at first because **PA4 is A2** on the Nucleo and **A4 is PC1**.

I soldered a wire from the X output to PA4 and the servo started moving. It's the orange wire on the back of the remote in the photo above.

## Building the firmware

```bash
git clone https://github.com/MertGokbudak/rc-avionics.git
```

Open STM32CubeIDE and import [nucleo_avionics](nucleo_avionics/) and [black_pill_avionics](black_pill_avionics/) as existing projects. Build each one separately.

| Project | Board | How I program it |
| --- | --- | --- |
| `nucleo_avionics` | Remote, STM32F446RE | Onboard ST-Link |
| `black_pill_avionics` | Plane, STM32F411CE | Nucleo's ST-Link over SWD |

For a quick check, I look for `CMD OK` and `TEL OK`, then move one axis at a time. If `JOY2X` changes on the LCD, I know the remote is reading the stick. I can then check whether servo 1 follows it.

I kept the [previous firmware on the legacy branch](https://github.com/MertGokbudak/rc-avionics/tree/legacy). That version uses a different joystick mapping and sends PWM signals to the ESC on PB1.

## First prototype

Before I made the PCBs, I used a Raspberry Pi 5 to display an artificial horizon and a map in a browser. In this video, I tilt the box holding the Black Pill and the horizon on my iPad moves with it.

https://github.com/user-attachments/assets/fbffd82b-b1e2-492d-a003-9c14ae281c42

| Remote on the breadboard | Plane electronics on perfboard |
| :---: | :---: |
| <img src="https://github.com/user-attachments/assets/341cf253-f78a-4512-8c74-1143c5a6a59d" width="260" alt="Nucleo and joystick on the breadboard"> | <img src="https://github.com/user-attachments/assets/832a784b-45a8-49b0-bd77-ac2ed5d4ab64" width="440" alt="Black Pill and sensors on perfboard"> |

The [Raspberry Pi reader](https://github.com/MertGokbudak/rc-avionics/tree/legacy/ground_pi) expects the older 20-byte packets. The current remote works on its own.
