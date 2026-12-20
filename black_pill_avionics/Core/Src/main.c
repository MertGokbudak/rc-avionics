#include <math.h>
#include "stm32f4xx.h"
#include "gpio.h"
#include "spi.h"
#include "i2c.h"
#include "uart.h"
#include "timers.h"
#include "bmp280.h"
#include "nrf24.h"
#include "cc1101.h"
#include "gps.h"

#define CMD_LEN 12
#define TELEM_LEN 21


uint8_t armed = 0;
uint8_t released = 0;

uint8_t cmd[CMD_LEN];

uint16_t joy_x, joy_y, pot, joy2_x, joy2_y;

uint8_t button, button2;
uint32_t last_cmd;

int16_t ax, ay, az;
int16_t roll, pitch;

int32_t bmp_temp;
int32_t bmp_press;
int32_t bmp_alt;

uint8_t bmp_id;
uint8_t bmp_ready;
uint8_t bmp_ok;

uint8_t telem[TELEM_LEN];


// nRF24 + CC1101
void spi1_init(void)
{
	gpio_init(GPIOA, 5, gpio_af, gpio_push_pull, 5); // SCK
	gpio_init(GPIOA, 6, gpio_af, gpio_push_pull, 5); // MISO
	gpio_init(GPIOA, 7, gpio_af, gpio_push_pull, 5); // MOSI

	spi_init(SPI1, spi_div4); // 4 MHz
}


void servo_init(void)
{
	gpio_init(GPIOB, 4, gpio_af, gpio_push_pull, 2); // servo1
	gpio_init(GPIOB, 5, gpio_af, gpio_push_pull, 2); // servo2
	gpio_init(GPIOB, 6, gpio_af, gpio_push_pull, 2); // servo3

	gpio_init(GPIOB, 1, gpio_output, gpio_push_pull, 0); // ESC disabled
	gpio_low(GPIOB, 1);

	pwm_init(TIM3, 1, 15, 19999);
	pwm_init(TIM3, 2, 15, 19999);
	pwm_init(TIM4, 1, 15, 19999);

	pwm_set(TIM3, 1, 1500);
	pwm_set(TIM3, 2, 1500);
	pwm_set(TIM4, 1, 1500);
}


uint8_t receive_command(void)
{
	if (nrf_receive(cmd, CMD_LEN) == 0)
		return 0;

	joy_x = cmd[0] | (cmd[1] << 8);
	joy_y = cmd[2] | (cmd[3] << 8);

	pot = cmd[4] | (cmd[5] << 8);

	button = cmd[6];

	joy2_x = cmd[7] | (cmd[8] << 8);
	joy2_y = cmd[9] | (cmd[10] << 8);

	button2 = cmd[11];

	if (joy_y > 4095 || joy2_x > 4095 ||
		joy2_y > 4095 || button2 > 2) {

		armed = 0;
		released = 0;
		return 0;
	}

	uint32_t now = TIM5->CNT;

	if (now - last_cmd >= 500000U) {
		armed = 0;
		released = 0;
	}

	// ARM - DISARM
	if (button2 == 0) {

		if (released < 2)
			released++;

	} else {

		if (armed && released > 0)
			armed = 0;

		else if (released == 2 && button2 == 2)
			armed = 1;

		released = 0;
	}

	pwm_set(TIM3, 1, 1000 + joy2_x * 1000 / 4095); // servo1
	pwm_set(TIM3, 2, 1000 + joy_y * 1000 / 4095);  // servo2
	pwm_set(TIM4, 1, 1000 + joy2_y * 1000 / 4095); // servo3

	last_cmd = now;

	GPIOC->ODR ^= (1U << 13); // LED

	return 1;
}


void check_failsafe(void)
{
	if (TIM5->CNT - last_cmd >= 500000U) {

		pwm_set(TIM3, 1, 1500);
		pwm_set(TIM3, 2, 1500);
		pwm_set(TIM4, 1, 1500);

		gpio_low(GPIOB, 1);

		armed = 0;
		released = 0;
	}
}


void i2c1_init(void)
{
	gpio_init(GPIOB, 8, gpio_af, gpio_open_drain, 4); // SCL
	gpio_init(GPIOB, 9, gpio_af, gpio_open_drain, 4); // SDA

	I2C_init(I2C1);
}


void read_mpu(void)
{
	uint8_t b[6];

	if (I2C_read(I2C1, 0x3B, 0x68, b, 6) == 0) {
		I2C_recover(I2C1, GPIOB, 8, 9);
		return;
	}

	ax = (int16_t)(b[0] << 8 | b[1]);
	ay = (int16_t)(b[2] << 8 | b[3]);
	az = (int16_t)(b[4] << 8 | b[5]);

	roll = atan2f(ay, az) * 572.96f;

	pitch = atan2f(-ax, sqrtf((float)ay * ay +
			(float)az * az)) * 572.96f;
}


uint8_t start_bmp(void)
{
	uint8_t ctrl = 0;

	bmp_id = bmp280_init();

	if (bmp_id != 0x58 && bmp_id != 0x60)
		return 0;

	if (I2C_read(I2C1, 0xF4, BMP280_ADDR, &ctrl, 1) == 0)
		return 0;

	if (ctrl != 0x57)
		return 0;

	bmp280_zero();

	return 1;
}


void read_bmp(void)
{
	int32_t t, p;

	bmp_ok = 0;

	if (!bmp_ready)
		return;

	if (bmp280_read(&t, &p) == 0)
		return;

	if (p < 30000 || p > 110000)
		return;

	bmp_temp = t;
	bmp_press = p;
	bmp_alt = bmp280_altitude_dm(bmp_press);

	bmp_ok = 1;
}


void send_telemetry(void)
{
	int16_t temp = bmp_temp / 10;

	telem[0] = roll;
	telem[1] = roll >> 8;

	telem[2] = pitch;
	telem[3] = pitch >> 8;

	telem[4] = bmp_alt;
	telem[5] = bmp_alt >> 8;

	telem[6] = temp;
	telem[7] = temp >> 8;

	telem[8] = gps_lat;
	telem[9] = gps_lat >> 8;
	telem[10] = gps_lat >> 16;
	telem[11] = gps_lat >> 24;

	telem[12] = gps_lon;
	telem[13] = gps_lon >> 8;
	telem[14] = gps_lon >> 16;
	telem[15] = gps_lon >> 24;

	telem[16] = gps_speed;
	telem[17] = gps_speed >> 8;

	telem[18] = gps_course;
	telem[19] = gps_course >> 8;

	telem[20] = armed;

	cc_send(telem, TELEM_LEN);
}


void radio_check(void)
{
	if (nrf_read(0x00) != 0x0F) {
		nrf_init_rx(CMD_LEN);
	}

	if (cc_read(0x06) != TELEM_LEN) {
		cc_init(TELEM_LEN);
	}
}


int main(void)
{
	RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN |
					RCC_AHB1ENR_GPIOBEN |
					RCC_AHB1ENR_GPIOCEN;

	nrf_csn_init();
	cc_csn_init();

	spi1_init();
	timer5_delay_init();

	servo_init();

	gpio_init(GPIOC, 13, gpio_output, gpio_push_pull, 0);

	delay5_us(100000);

	i2c1_init();

	I2C_recover(I2C1, GPIOB, 8, 9);

	I2C_write(I2C1, 0x6B, 0x68, 0x00); // MPU6050 wake up

	delay5_us(10000);

	bmp_ready = start_bmp();

	if (!bmp_ready) {

		delay5_us(100000);

		I2C_recover(I2C1, GPIOB, 8, 9);

		bmp_ready = start_bmp();
	}

	gps_init();

	nrf_init_rx(CMD_LEN);
	cc_init(TELEM_LEN);

	uint32_t last_telem = TIM5->CNT;

	while (1) {

		receive_command();

		check_failsafe();

		gps_update();

		if (TIM5->CNT - last_telem >= 100000) { // 10 Hz

			last_telem += 100000;

			read_mpu();
			read_bmp();

			send_telemetry();

			radio_check();
		}
	}
}
