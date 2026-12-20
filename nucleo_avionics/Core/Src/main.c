#include "stm32f4xx.h"
#include "gpio.h"
#include "spi.h"
#include "adc.h"
#include "lcd.h"
#include "timers.h"
#include "nrf24.h"
#include "cc1101.h"

#define CMD_LEN 12
#define TELEM_LEN 21
#define PRIVATE 1


uint8_t cmd[CMD_LEN];

uint16_t joy_x = 2048;
uint16_t joy_y, joy2_x, joy2_y;

uint16_t pot = 0; // ESC disabled
uint16_t pot_lcd;

uint8_t button = 0;
uint8_t button2;

uint8_t telem[TELEM_LEN];

int16_t roll, pitch, alt, temp, speed, course;
int32_t lat, lon;

uint8_t cmd_ok, tel_ok;
uint8_t tel_miss = 25;

uint8_t armed;


void spi1_init(void)
{
	gpio_init(GPIOB, 3, gpio_af, gpio_push_pull, 5); // SCK
	gpio_init(GPIOB, 4, gpio_af, gpio_push_pull, 5); // MISO
	gpio_init(GPIOB, 5, gpio_af, gpio_push_pull, 5); // MOSI

	GPIOB->OSPEEDR |= (1U << (3 * 2)) | (1U << (5 * 2));

	spi_init(SPI1, spi_div4); // 4 MHz
}


void inputs_init(void)
{
	gpio_init(GPIOA, 1, gpio_analog, gpio_push_pull, 0); // joy Y
	gpio_init(GPIOA, 4, gpio_analog, gpio_push_pull, 0); // joy2 X
	gpio_init(GPIOC, 1, gpio_analog, gpio_push_pull, 0); // joy2 Y
	gpio_init(GPIOB, 0, gpio_analog, gpio_push_pull, 0); // pot

	adc_init(ADC1);

	ADC1->SMPR2 |= (4U << 3) | (4U << 12);
	ADC1->SMPR2 |= (4U << 24); // pot ch8
	ADC1->SMPR1 |= (4U << 3);

	gpio_init(GPIOC, 3, gpio_input, gpio_push_pull, 0); // joy2 button
	GPIOC->PUPDR |= (1U << (3 * 2)); // pull-up
}


uint8_t input_percent(uint16_t value)
{
	return (value * 100U + 2047U) / 4095U;
}


void read_inputs(void)
{
	joy_y = adc_read(ADC1, 1);
	joy2_x = adc_read(ADC1, 4);
	joy2_y = adc_read(ADC1, 11);
	pot_lcd = adc_read(ADC1, 8);

	if ((GPIOC->IDR >> 3) & 1) {

		button2 = 0;

	} else if (button2 == 0) {

		if (input_percent(joy_y) > 90 &&
			input_percent(pot_lcd) < 5)
			button2 = 2;
		else
			button2 = 1;
	}
}


void send_command(void)
{
	cmd[0] = joy_x & 0xFF;
	cmd[1] = joy_x >> 8;

	cmd[2] = joy_y & 0xFF;
	cmd[3] = joy_y >> 8;

	cmd[4] = pot & 0xFF;
	cmd[5] = pot >> 8;

	cmd[6] = button;

	cmd[7] = joy2_x & 0xFF;
	cmd[8] = joy2_x >> 8;

	cmd[9] = joy2_y & 0xFF;
	cmd[10] = joy2_y >> 8;

	cmd[11] = button2;

	nrf_send(cmd, CMD_LEN);
}


int16_t get16(int i)
{
	return telem[i] | (telem[i + 1] << 8);
}


int32_t get32(int i)
{
	return (uint32_t)telem[i] |
			((uint32_t)telem[i + 1] << 8) |
			((uint32_t)telem[i + 2] << 16) |
			((uint32_t)telem[i + 3] << 24);
}


uint8_t receive_telemetry(void)
{
	if (cc_receive(telem, TELEM_LEN) == 0)
		return 0;

	roll = get16(0);
	pitch = get16(2);
	alt = get16(4);
	temp = get16(6);

	lat = get32(8);
	lon = get32(12);

	speed = get16(16);
	course = get16(18);

	armed = telem[20];

	return 1;
}


void screen_labels(void)
{
	lcd_fill(0, 0, 320, 240, BLACK);

	lcd_text(4, 6, "CMD", MAGENTA, BLACK, 2);
	lcd_text(164, 6, "TEL", MAGENTA, BLACK, 2);

	lcd_fill(0, 28, 320, 1, GRAY);

	lcd_text(4, 38, "ROLL", BLUE, BLACK, 2);
	lcd_text(164, 38, "PITCH", BLUE, BLACK, 2);

	lcd_text(4, 64, "ALT", BLUE, BLACK, 2);
	lcd_text(164, 64, "TEMP", BLUE, BLACK, 2);

	lcd_fill(0, 90, 320, 1, GRAY);

	lcd_text(4, 100, "LAT", CYAN, BLACK, 2);
	lcd_text(4, 126, "LON", CYAN, BLACK, 2);

	lcd_text(4, 152, "SPEED", CYAN, BLACK, 2);
	lcd_text(164, 152, "CRS", CYAN, BLACK, 2);

	lcd_fill(0, 178, 320, 1, GRAY);

	lcd_text(4, 188, "MOTOR", CYAN, BLACK, 2);
	lcd_text(164, 188, "POT", CYAN, BLACK, 2);

	lcd_fill(0, 210, 320, 1, GRAY);

	lcd_text(10, 221, "JOY1Y", YELLOW, BLACK, 1);
	lcd_text(118, 221, "JOY2X", YELLOW, BLACK, 1);
	lcd_text(226, 221, "JOY2Y", YELLOW, BLACK, 1);
}


void lcd_percent(uint16_t x, uint16_t y, uint16_t value)
{
	uint16_t percent = input_percent(value);

	lcd_text(x, y, "%", WHITE, BLACK, 2);
	lcd_number(x + 12, y, percent, 3, WHITE, BLACK, 2);
}


void screen_update(uint8_t step)
{
	switch (step) {

	case 0:
		if (cmd_ok)
			lcd_text(52, 6, "OK  ", GREEN, BLACK, 2);
		else
			lcd_text(52, 6, "LOST", RED, BLACK, 2);

		if (tel_ok)
			lcd_text(212, 6, "OK  ", GREEN, BLACK, 2);
		else
			lcd_text(212, 6, "LOST", RED, BLACK, 2);
		break;

	case 1:
		lcd_number(70, 38, roll / 10, 6, WHITE, BLACK, 2);
		break;

	case 2:
		lcd_number(230, 38, pitch / 10, 6, WHITE, BLACK, 2);
		break;

	case 3:
		lcd_number(70, 64, alt / 10, 6, WHITE, BLACK, 2);
		break;

	case 4:
		lcd_number(230, 64, temp / 10, 6, WHITE, BLACK, 2);
		break;

	case 5:
		if (PRIVATE) {
			lcd_number(70, 100, lat / 100000, 4, WHITE, BLACK, 2);
			lcd_text(118, 100, "*****", WHITE, BLACK, 2);
		} else {
			lcd_number(70, 100, lat, 10, WHITE, BLACK, 2);
		}
		break;

	case 6:
		if (PRIVATE) {
			lcd_number(70, 126, lon / 100000, 4, WHITE, BLACK, 2);
			lcd_text(118, 126, "*****", WHITE, BLACK, 2);
		} else {
			lcd_number(70, 126, lon, 10, WHITE, BLACK, 2);
		}
		break;

	case 7:
		lcd_number(70, 152, speed / 10, 6, WHITE, BLACK, 2);
		break;

	case 8:
		lcd_number(230, 152, course / 10, 6, WHITE, BLACK, 2);
		break;

	case 9:
		if (!tel_ok)
			lcd_text(70, 188, "---  ", GRAY, BLACK, 2);
		else if (armed)
			lcd_text(70, 188, "ARMED", RED, BLACK, 2);
		else
			lcd_text(70, 188, "SAFE ", GREEN, BLACK, 2);
		break;

	case 10:
		lcd_percent(230, 188, pot_lcd);
		break;

	case 11:
		lcd_percent(48, 218, joy_y);
		break;

	case 12:
		lcd_percent(156, 218, joy2_x);
		break;

	case 13:
		lcd_percent(264, 218, joy2_y);
		break;
	}
}


int main(void)
{
	RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN |
					RCC_AHB1ENR_GPIOBEN |
					RCC_AHB1ENR_GPIOCEN;

	nrf_csn_init();
	cc_csn_init();

	gpio_init(GPIOC, 8, gpio_output, gpio_push_pull, 0); // touch CS
	gpio_high(GPIOC, 8);

	spi1_init();
	timer5_delay_init();
	lcd_init();

	nrf_init();
	cc_init(TELEM_LEN);
	cc_listen();

	inputs_init();
	screen_labels();

	uint32_t last_loop = TIM5->CNT;
	uint8_t step = 0;

	while (1) {

		while (TIM5->CNT - last_loop < 20000); // 50 Hz

		last_loop += 20000;

		read_inputs();

		cmd_ok = nrf_ack_ok();

		send_command();

		if (receive_telemetry())
			tel_miss = 0;
		else if (tel_miss < 25)
			tel_miss++;

		if (tel_miss < 25)
			tel_ok = 1;
		else
			tel_ok = 0;

		screen_update(step);

		step++;

		if (step > 13)
			step = 0;
	}
}
