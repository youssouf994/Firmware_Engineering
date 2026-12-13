#pragma once
#include <Arduino.h>
#include "bsp_api.h"   // header Renesas FSP: R_ADC0, R_PFS, R_PMISC, R_PORT3, R_BSP_MODULE_START

// Mapping Uno R4 WiFi (variants/UNOWIFIR4/variant.cpp):
//   A0 = P014 (porta 0, pin 14) = canale ADC AN009
//   D8 = P304 (porta 3, pin 4)
#define MQ2_AO_PORT  0
#define MQ2_AO_PIN   14
#define MQ2_AO_CH    9
#define MQ2_DO_PORT  3
#define MQ2_DO_PIN   4

void     mq2_pin_init();     // configura A0 come analogico e D8 come ingresso digitale
void     mq2_adc_init();     // accende e configura l'ADC14 (14 bit, scansione singola)
uint16_t mq2_adc_read();     // una conversione, 0..16383
bool     mq2_do_level();     // true = HIGH = sotto soglia; false = LOW = gas sopra soglia
