#pragma once
#include "Arduino.h"
#include <Arduino_FreeRTOS.h>

struct mq2Sample //il dato che viaggia nella coda: solo misure
{
  uint32_t t_ms;
  uint16_t raw;
  bool doLevel;
};

struct sensorContract //cosa serve al task che legge
{
  QueueHandle_t queue; //la coda
  uint32_t periodMs; //la frequenza delle misurazioni
  uint8_t n_avg; //il numero di campioni da mediare
};

struct printerContract //cosa serve al task che stampa
{
  QueueHandle_t queue; //la coda
  uint32_t warmup_ms; 
  float vccV;//voltaggio
  float rl_ohm;//resistenza
};

extern printerContract printer_contract;
extern sensorContract sensor_contract;