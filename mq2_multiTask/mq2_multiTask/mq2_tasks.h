#pragma once
#include "Arduino.h"
#include "mq2_data.h"

class gestore_tasks
{
  public:
    gestore_tasks();
    void begin();
    static void task_sensore(void *pvParameters);
    static void task_stampa(void *pvParameters);
};


