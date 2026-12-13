#include "mq2_data.h"

sensorContract sensor_contract=
{
  nullptr, //coda
  500, //periodMs
  8 //n_avg
};

printerContract printer_contract=
{
  nullptr, //coda
  5UL * 60UL * 1000UL, //warmup_ms = 5 min
  5.0f, //vcc
  20000.0f //resistenza
};