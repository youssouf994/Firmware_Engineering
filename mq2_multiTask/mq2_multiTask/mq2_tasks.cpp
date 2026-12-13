#include "Arduino.h"
#include <Arduino_FreeRTOS.h>
#include "mq2_data.h"
#include "mq2_tasks.h"
#include "mq2_ll.h"

TaskHandle_t taskhandle_sensore, taskhandle_stampa;



gestore_tasks::gestore_tasks()
{
  
}

void gestore_tasks::begin()
{
  Serial.begin(115200);
  sensor_contract.queue=xQueueCreate(10, sizeof(mq2Sample));
  printer_contract.queue=sensor_contract.queue;
  xTaskCreate(task_sensore, "task sensore", 512/4, &sensor_contract, 2, &taskhandle_sensore);
  xTaskCreate(task_stampa, "task stampa", 1024/4, &printer_contract, 1, &taskhandle_stampa);
  vTaskStartScheduler();
}


void gestore_tasks::task_sensore(void *pvParameters)
{
  sensorContract *c = static_cast<sensorContract*>(pvParameters);
  mq2_pin_init();
  mq2_adc_init();

  TickType_t last = xTaskGetTickCount();
  for(;;)
  {
    uint32_t acc=0;

    for(uint8_t i=0;i< c->n_avg;i++)
      acc+=mq2_adc_read();

    mq2Sample s;
    s.t_ms=millis();
    s.raw=acc/ c->n_avg;
    s.doLevel= mq2_do_level();
    xQueueSend(c->queue, &s, 0);

    vTaskDelayUntil(&last, pdMS_TO_TICKS(c->periodMs));

  }

  
}

void gestore_tasks::task_stampa(void *pvParameters)
{
  printerContract *c= static_cast<printerContract*>(pvParameters);
  mq2Sample s;
  Serial.println(F("t_ms,raw14,volt,rs_kohm,do_level,state"));

  for(;;)
  { 
    xQueueReceive(c->queue, &s, portMAX_DELAY);
    float volt= s.raw * c->vccV / 16383.0f;
    float rs =(volt > 0.001f) ? c->rl_ohm * (c->vccV-volt) / volt : 0.0f;
    Serial.println(F("t_ms,raw14,volt,rs_kohm,do_level,state"));
    Serial.print(s.t_ms);              Serial.print(',');
    Serial.print(s.raw);               Serial.print(',');
    Serial.print(volt, 3);             Serial.print(',');
    Serial.print(rs / 1000.0f, 2);     Serial.print(',');
    Serial.print(s.doLevel);           Serial.print(',');
    Serial.println(s.t_ms < c->warmup_ms ? "WARMUP" : "READY");
  }
}





