# mq2_multiTask

A **FreeRTOS** application for the **Arduino UNO R4 WiFi** that reads an **MQ2 gas sensor** through a **register-level driver** (no `analogRead` / `digitalRead`) and streams the measurements as CSV over the serial port.

The project is a fork of [`matrix_game_multi_task`](../../tree/matrix_game_multi_task): it keeps the same layout (data module, task class, minimal `.ino`) and introduces the first **FreeRTOS queue** of the repository, replacing the shared buffer used by the matrix projects.

> **Target board: Arduino UNO R4 WiFi.** The driver writes directly to the registers of the Renesas RA4M1 (PFS, ADC14, PORT3) and uses the pin mapping of the UNO R4 WiFi, so it will not run on other boards.

## Table of contents

1. [Overview](#overview)
2. [Wiring](#wiring)
3. [File structure](#file-structure)
4. [Architecture](#architecture)
5. [Data structures](#data-structures)
6. [Tasks](#tasks)
7. [The low-level driver](#the-low-level-driver)
8. [Output](#output)
9. [Why a warm-up](#why-a-warm-up)
10. [Build and run](#build-and-run)
11. [Learning log: mistakes and fixes](#learning-log-mistakes-and-fixes)
12. [Known limitations](#known-limitations)
13. [Possible next steps](#possible-next-steps)

## Overview

Two tasks split the work:

- **`task_sensore`** owns the hardware. Every **500 ms** it averages 8 ADC conversions of the sensor's analog output, reads the digital threshold output and sends one sample to a queue.
- **`task_stampa`** sleeps on the queue. When a sample arrives it converts it into voltage and sensor resistance, decides whether the sensor is still warming up and prints one CSV line.

The sensor task measures. The printer task computes and prints. They share nothing except the queue.

## Wiring

| MQ2 module | UNO R4 WiFi | MCU pin |
|---|---|---|
| VCC | 5V | - |
| GND | GND | - |
| AO (analog out) | A0 | P014, ADC channel AN009 |
| DO (digital out) | D8 | P304 |

Power the module from **5 V**: the heater draws about 150 mA and does not work at 3.3 V. A ~100 nF capacitor between AO and GND helps the ADC (AO has a high output impedance).

## File structure

```
mq2_multiTask/
├── README.md
└── mq2_multiTask/
    ├── mq2_multiTask.ino   Entry point: global gestore_tasks + setup()/loop()
    ├── mq2_tasks.h         Declaration of the gestore_tasks class
    ├── mq2_tasks.cpp       begin(), queue creation and the two task bodies
    ├── mq2_data.h          Sample and contract structs, extern declarations
    ├── mq2_data.cpp        Definition of the two contracts with their parameters
    ├── mq2_ll.h            Register-level driver: pin mapping and API
    └── mq2_ll.cpp          Register-level driver: PFS, ADC14, GPIO
```

| File | Responsibility |
|---|---|
| `mq2_multiTask.ino` | Creates `gestore_tasks scheduler` and calls `scheduler.begin()`. `loop()` stays empty |
| `mq2_tasks.h/.cpp` | Starts `Serial`, creates the queue, creates both tasks and starts the scheduler |
| `mq2_data.h/.cpp` | The data layer: what travels in the queue and what each task is configured with |
| `mq2_ll.h/.cpp` | The hardware layer: the only code that touches MCU registers |

## Architecture

```
                 ┌───────────────────────────────┐
                 │ mq2_multiTask.ino             │
                 │  setup() → scheduler.begin()  │
                 └───────────────┬───────────────┘
                                 │
                 ┌───────────────▼───────────────┐
                 │ gestore_tasks::begin()        │
                 │  Serial.begin(115200)         │
                 │  queue = xQueueCreate(10, …)  │
                 │  create task_sensore (prio 2) │
                 │  create task_stampa  (prio 1) │
                 │  vTaskStartScheduler()        │
                 └──────┬─────────────────┬──────┘
                        │                 │
      ┌─────────────────▼──────┐   ┌──────▼─────────────────────┐
      │ task_sensore           │   │ task_stampa                │
      │ &sensor_contract       │   │ &printer_contract          │
      │  mq2_adc_read() x8     │   │  xQueueReceive (blocks)    │
      │  mq2_do_level()        │   │  volt, Rs, WARMUP/READY    │
      │  xQueueSend ───────────┼──►│  Serial.print CSV          │
      │  vTaskDelayUntil 500ms │ Q │                            │
      └───────────┬────────────┘   └────────────────────────────┘
                  │ registers
      ┌───────────▼────────────┐
      │ mq2_ll (PFS/ADC/PORT3) │
      └────────────────────────┘
```

### Why a queue instead of a shared buffer

In the matrix projects every task wrote into the same global `Message`. For an LED frame that is harmless: a half-updated frame is invisible. For sensor data it is a real bug: a reader could get the new `raw` together with the old timestamp, a sample that never existed.

A FreeRTOS queue **copies** the whole sample in on `xQueueSend` and copies it out on `xQueueReceive`. Producer and consumer never touch the same memory, so every sample the printer sees is complete and consistent.

## Data structures

All defined in `mq2_data.h`.

### `mq2Sample`: what travels in the queue

```cpp
struct mq2Sample
{
  uint32_t t_ms;     // millis() at the moment of the reading
  uint16_t raw;      // average of n_avg conversions, 0..16383 (14 bit)
  bool     doLevel;  // DO pin: 1 = below threshold, 0 = gas above threshold
};
```

It holds **only measurements**, things only the hardware knows. Everything that can be derived (`volt`, `Rs`, the warm-up state) is computed by the consumer. This keeps the sensor task short and the sample small (8 bytes), and if a parameter like `rl_ohm` changes, only one task is affected.

### Contracts: what each task needs to do its job

```cpp
struct sensorContract  { QueueHandle_t queue; uint32_t periodMs; uint8_t n_avg; };
struct printerContract { QueueHandle_t queue; uint32_t warmup_ms; float vccV; float rl_ohm; };
```

A pointer to each contract is passed through `pvParameters`, the same pattern as `Contract` in the matrix project. The two contracts are **defined** once in `mq2_data.cpp` and **declared** `extern` in `mq2_data.h`, because `begin()` in another file needs them.

| Parameter | Value | Why |
|---|---|---|
| `periodMs` | 500 | One sample every half second |
| `n_avg` | 8 | Averaging 8 conversions reduces ADC noise |
| `warmup_ms` | 5 min | See [Why a warm-up](#why-a-warm-up) |
| `vccV` | 5.0 | ADC reference (AVCC). Measure the real 5V pin with a multimeter for better accuracy |
| `rl_ohm` | 20 kΩ | Load resistor on the MQ2 module |

The `queue` field is initialized to `nullptr`: a queue is allocated at **runtime** by `xQueueCreate`, which cannot run inside a static initializer. `begin()` creates it and writes the **same handle** into both contracts, so both tasks talk on the same channel.

## Tasks

| Task | Priority | Stack | Wakes up on |
|---|---|---|---|
| `task_sensore` | 2 | 512 bytes (`512/4` words) | `vTaskDelayUntil`, every 500 ms |
| `task_stampa` | 1 | 1 KB (`1024/4` words) | `xQueueReceive`, every new sample |

### `task_sensore`

1. Initializes pins and ADC **once**, before the loop. This task owns the sensor hardware (*ownership*: one peripheral, one owner).
2. In each cycle: sums `n_avg` conversions into a `uint32_t` accumulator, builds a **local** `mq2Sample`, sends it with `xQueueSend(..., 0)`.
3. Sleeps with `vTaskDelayUntil(&last, period)`.

Details that matter:

- **`vTaskDelayUntil` instead of `vTaskDelay`.** `vTaskDelay(500)` means "500 ms from now", so the period becomes 500 ms plus the time spent reading and the error accumulates. `vTaskDelayUntil` wakes the task at `last + 500`, so samples are exactly 500 ms apart (visible in the `t_ms` column).
- **The accumulator is `uint32_t`.** 8 × 16383 = 131064 does not fit in a `uint16_t` (max 65535).
- **Timeout 0 on send.** If the queue is full the sample is dropped instead of blocking the producer: losing one sample is better than breaking the timing of all the following ones.

### `task_stampa`

1. Prints the CSV header once at start-up.
2. In each cycle: blocks on `xQueueReceive(..., portMAX_DELAY)`, computes, then prints the **header again** followed by the data line.

Repeating the header is a deliberate choice: on the UNO R4 the serial port is native USB, and anything printed before the Serial Monitor is opened is lost. With the header before every line, the meaning of each column is always on screen, whenever the monitor is opened. The cost is twice the serial traffic, and the output is not a clean CSV file (header lines have to be filtered out before importing it into a spreadsheet).

No `vTaskDelay` is needed: while the queue is empty the task is in the **Blocked** state and uses no CPU, and the kernel wakes it when a sample arrives. The queue sets the pace. This is event-driven, as opposed to the periodic polling of the matrix project.

It runs at a **lower priority** than the sensor because it has no timing constraint. If it falls behind, the 10-slot queue absorbs the delay. Its stack is bigger because `Serial.print(float, n)` needs room to format numbers. A stack overflow in FreeRTOS corrupts other memory and causes random crashes, so it is better to be generous.

Formulas:

```
volt = raw * VCC / 16383
Rs   = RL * (VCC - volt) / volt        (the module is a voltage divider: Vout = VCC * RL / (Rs + RL))
```

The `volt > 0.001` guard avoids a division by zero when AO is at 0 V.

## The low-level driver

`mq2_ll.cpp` replaces the Arduino core calls with direct register access on the RA4M1:

| Function | What it does |
|---|---|
| `mq2_pin_init()` | Unlocks the PFS write protection (`PWPR`), sets P014 to analog mode (`ASEL`) and P304 as a plain digital input, locks `PWPR` again |
| `mq2_adc_init()` | Takes the ADC out of module-stop (`R_BSP_MODULE_START`), selects single scan, 14-bit resolution, channel AN009 (`ADANSA`), maximum sampling time (`ADSSTR`) for the high-impedance AO output |
| `mq2_adc_read()` | Sets `ADST` to start a conversion, waits for the hardware to clear it (with a timeout guard), reads `ADDR[9]` |
| `mq2_do_level()` | Reads bit 4 of `PORT3->PIDR` |

Do not mix this driver with `analogRead()` in the same program: both configure the same ADC registers.

## Output

Serial Monitor at **115200 baud**. First real output from the board (each data line is preceded by the header):

```
26500,6154,1.878,33.24,1,WARMUP
t_ms,raw14,volt,rs_kohm,do_level,state
27000,6152,1.878,33.26,1,WARMUP
t_ms,raw14,volt,rs_kohm,do_level,state
27500,6145,1.875,33.32,1,WARMUP
t_ms,raw14,volt,rs_kohm,do_level,state
28000,6141,1.874,33.36,1,WARMUP
t_ms,raw14,volt,rs_kohm,do_level,state
28500,6137,1.873,33.39,1,WARMUP
```

How to read it:

- `t_ms` increases by exactly 500: the period is respected.
- `raw` around 6150 out of 16383 means about 1.88 V, a plausible clean-air value: the register-level ADC works.
- `raw` slowly drifts: the sensor is still warming up.
- `do_level = 1`: no gas above the threshold set by the module's trimmer.

Quick test: bring an **unlit** lighter close to the sensor and release some gas. `raw` and `volt` rise, `rs_kohm` falls and, past the threshold, `do_level` becomes `0`.

Because the header is repeated before every line, there is no need to press RESET to see it: open the monitor at any time.

## Why a warm-up

The MQ2 is a metal-oxide (SnO₂) sensor with a built-in heater:

1. The heater brings the SnO₂ to about 200–300 °C. Cold, the material barely reacts.
2. At that temperature oxygen from the air sticks to the surface and traps electrons, so the resistance Rs is high.
3. A combustible gas reacts with that oxygen, frees the electrons, and Rs drops.

At power-up neither the temperature nor the oxygen layer is stable, and humidity and contaminants collected while the sensor was off have to burn away. Until then Rs drifts on its own and readings mean nothing.

The manufacturer recommends **24–48 h** of preheating for a new sensor or one unused for more than a month. The original tutorial used 20 s, which is far too short. **5 minutes** is a reasonable compromise for a sensor used recently. It is only a parameter in `printer_contract`, not a magic number. The drift is visible in the output above.

## Build and run

1. Wire the sensor as in [Wiring](#wiring).
2. Open `mq2_multiTask/mq2_multiTask.ino` in Arduino IDE 2.x.
3. Select **Arduino UNO R4 WiFi** and the correct port.
4. Install `Arduino_FreeRTOS` from the Library Manager if missing.
5. Upload and open the Serial Monitor at 115200 baud.

## Learning log: mistakes and fixes

The project was written step by step, compiling after every change. These are the mistakes made along the way, in order. Each one is a lesson worth more than the final code.

### Build structure

**1. Including a `.cpp` file.** `mq2_data.h` contained `#include <mq2_data.cpp>` → `fatal error: mq2_data.cpp: No such file or directory`.
*Lesson:* the compiler builds each `.cpp` separately (a *translation unit*) and the linker joins them. A header is a *promise* ("this exists"), the `.cpp` is where it actually lives. Including a `.cpp` would define its variables in every file that includes the header → `multiple definition` at link time. And `<...>` searches only the libraries, while `"..."` searches the sketch folder first.
*Fix:* never include a `.cpp`. Use quotes for your own headers.

**2. Using a type before declaring it.** `sensorContract` used `mq2Sample`, declared further down the file.
*Lesson:* the compiler reads top to bottom. A type exists only from the line where it is declared.
*Fix:* declare `mq2Sample` first.

### Choosing types

**3. A queue declared as `mq2Sample *`.** That is a pointer to one sample in memory, which is the shared buffer again.
*Fix:* `QueueHandle_t`, a handle to a kernel object, from `<Arduino_FreeRTOS.h>`.

**4. `float` for counts and times.** `avg` (the number of readings) and `warmup_ms` were `float`.
*Lesson:* a count is an integer. Times in ms compare with `millis()`, which is `uint32_t`, and a `float` has only 24 bits of precision.
*Fix:* `uint8_t n_avg`, `uint32_t warmup_ms`.

**5. "Wouldn't a `uint32_t n_avg` prevent the overflow?"** No. The overflow risk is in the variable holding the **sum** (`acc`), not in the one holding how many readings to take. A type only protects its own variable.
*Lesson:* for each variable, ask what the largest value **it** can hold is.

**6. Not knowing what to declare `extern`.**
*Lesson:* the definition (`sensorContract sensor_contract = {...};` in the `.cpp`) creates the variable once. The `extern` declaration in the `.h` lets other files use it. Only globals used by other files need it, here the two contracts. `mq2Sample` is a type, not a variable, and the queue handle already lives inside the contracts.

**7. Leftover code from the fork.** `mq2_data.cpp` still defined `Message` and `Contract`, which no longer existed.
*Fix:* rewrite the file with the new contracts. When forking, remove everything that no longer applies.

### Names

**8. A task handle with the same name as the task function** (`TaskHandle_t task_sensore`) made `&task_sensore` ambiguous.
*Fix:* distinct names (`taskhandle_sensore`).

**9. Passing the type instead of the variable:** `&sensorContract` instead of `&sensor_contract`. A type has no address, it takes no memory.

**10. Typo:** `sensoretask_stampa` instead of `task_stampa`.

### Logic bugs the compiler cannot see

**11. `vTaskDelayUntil` outside `for(;;)`.** The loop never ends, so the delay never ran: the task would spin at 100% CPU.
*Lesson:* in a task, what runs every cycle goes **inside** `for(;;)`, what runs once goes **before** it.

**12. Building and sending the sample inside the averaging loop.** That sent 8 half-finished samples per cycle, with fields swapped (`raw = n_avg`, `doLevel = acc`).
*Fix:* two levels: the inner loop only sums, then one sample is filled with `raw = acc / n_avg` and `doLevel = mq2_do_level()`.

**13. Accumulator never reset.** `acc` was declared before `for(;;)`, so the average kept growing until overflow.
*Fix:* declare it inside the loop: `uint32_t acc = 0;`.

**14. The queue was never created.** It compiled, but `xQueueSend` on `nullptr` would crash the kernel.
*Fix:* `xQueueCreate` in `begin()`, **before** creating the tasks.

**15. The printer task received the sensor contract.** `xTaskCreate(task_stampa, ..., &sensor_contract, ...)`.
*Lesson:* `pvParameters` is a `void*`, which loses the type, so the compiler cannot help. The task would read the sensor contract's memory as if it were a `printerContract`: the queue (first field in both) would work by luck, `warmup_ms` would be 500, `vccV` garbage, and `rl_ohm` read past the end of the struct. Always double-check which contract goes to which task.

**16. `xQueueReceive` outside the loop.** One sample received, then printed forever at full speed. Same lesson as #11.

### Printing

**17. Lines copied from the original sketch** used variables that no longer exist (`now`, `raw`, `WARMUP_MS`). Everything now comes from two sources: the sample `s` and the contract `c`.

**18. Calling `mq2_do_level()` from the printer task.** It would compile, but it breaks *ownership* (the hardware belongs to the sensor task) and *coherence* (DO read now, `raw` read up to 500 ms earlier: two instants in one CSV line).
*Fix:* `s.doLevel`.

**19. Printing constants instead of results:** `c->vccV` instead of `volt` (always `5.000`) and `c->warmup_ms` instead of the state (always `300000`).

**20. `Serial.print(s.raw, 1)`.** For integers the second argument is the **number base**, not the number of decimals.

**21. The CSV header was not visible at boot.** Native USB loses whatever is printed before the monitor is open, so the single header printed at start-up was never seen.
*Choice:* print the header inside `for(;;)` too, before every data line, so it is always on screen. The alternative was to print it once, open the monitor and press RESET. The repeated header was kept, accepting the extra serial traffic.

### Method

- **Always compile.** Every step ended with a successful build, so each new error came from the last change.
- **"It compiles" is not "it works".** Bugs 11–16 and 18–19 all compiled. They were found by reading the code and asking what it does at runtime.

## Known limitations

- The warm-up state is a fixed timer, not a measurement of stability.
- `mq2_adc_read()` busy-waits for the conversion (a few µs). Acceptable here, but it could use the ADC end-of-scan interrupt.
- `vccV` is a nominal 5.0 V. USB voltage varies, and every derived value inherits the error.
- No calibration to ppm: the output is Rs, not a gas concentration.

## Possible next steps

- **Send the data over WiFi.** The UNO R4 WiFi has an ESP32-S3 coprocessor driven through the `WiFiS3` library, owned by a new `task_wifi`. Design question: `xQueueReceive` *removes* items, so two consumers on one queue would split the samples between them.
- Declare `READY` when the readings stop drifting (for example, `raw` changes less than a threshold over 30 s) instead of after a fixed time.
- Adapt the output for the Serial Plotter (numeric columns only, no repeated header).
