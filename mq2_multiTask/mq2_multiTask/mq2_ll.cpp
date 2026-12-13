#include "mq2_ll.h"

// ---------------------------------------------------------------------------
// 1) PFS (Pin Function Select): ogni pin ha un registro PmnPFS a 32 bit.
//    E' protetto da scrittura: prima lo si sblocca con PWPR, poi lo si richiude.
// ---------------------------------------------------------------------------
static inline void pfs_unlock() {
  R_PMISC->PWPR = 0;                           // B0WI = 0  -> permette di scrivere PFSWE
  R_PMISC->PWPR = R_PMISC_PWPR_PFSWE_Msk;      // PFSWE = 1 -> permette di scrivere i PmnPFS
}

static inline void pfs_lock() {
  R_PMISC->PWPR = 0;                           // PFSWE = 0
  R_PMISC->PWPR = R_PMISC_PWPR_B0WI_Msk;       // B0WI = 1  -> richiude tutto
}

void mq2_pin_init() {
  pfs_unlock();

  // AO su A0 (P014): ASEL=1 collega il pin al convertitore analogico.
  // Tutti gli altri bit a 0: PMR=0 (funzione GPIO, non periferica),
  // PDR=0 (ingresso), PCR=0 (niente pull-up interno).
  R_PFS->PORT[MQ2_AO_PORT].PIN[MQ2_AO_PIN].PmnPFS = R_PFS_PORT_PIN_PmnPFS_ASEL_Msk;

  // DO su D8 (P304): GPIO ingresso digitale, nessun pull-up (il modulo ha il suo).
  R_PFS->PORT[MQ2_DO_PORT].PIN[MQ2_DO_PIN].PmnPFS = 0;

  pfs_lock();
}

// ---------------------------------------------------------------------------
// 2) ADC14: scansione singola di un solo canale, 14 bit, dato allineato a destra
// ---------------------------------------------------------------------------
void mq2_adc_init() {
  // Toglie l'ADC dal "module stop" (clock spento di default per risparmiare corrente).
  // La macro FSP sa quale bit di quale MSTPCR toccare per questo MCU.
  R_BSP_MODULE_START(FSP_IP_ADC, 0);

  R_ADC0->ADCSR = 0;                                   // ADST=0, ADCS=00 (single scan)
  R_ADC0->ADCER = (3U << R_ADC0_ADCER_ADPRC_Pos);      // ADPRC=11 -> 14 bit; ADRFMT=0 -> allineato a destra

  R_ADC0->ADANSA[0] = (1U << MQ2_AO_CH);               // convertire solo AN009 (bit 9)
  R_ADC0->ADANSA[1] = 0;

  // Tempo di campionamento del canale (in "sample state" = cicli di clock ADC).
  // L'uscita AO dell'MQ2 ha impedenza alta (decine di kohm): serve tempo per caricare
  // il condensatore interno di sample&hold. 255 e' il massimo.
  R_ADC0->ADSSTR[MQ2_AO_CH] = 0xFF;
}

uint16_t mq2_adc_read() {
  R_ADC0->ADCSR |= R_ADC0_ADCSR_ADST_Msk;              // ADST=1: parte la conversione

  uint32_t guard = 200000;                             // evita di restare appeso se qualcosa non va
  while ((R_ADC0->ADCSR & R_ADC0_ADCSR_ADST_Msk) && --guard) { }
  // in modalita' single scan l'hardware riporta ADST a 0 a fine conversione

  return R_ADC0->ADDR[MQ2_AO_CH];                      // registro dati del canale 9
}

// ---------------------------------------------------------------------------
// 3) GPIO in lettura: PIDR = Port Input Data Register (un bit per pin della porta)
// ---------------------------------------------------------------------------
bool mq2_do_level() {
  return (R_PORT3->PIDR >> MQ2_DO_PIN) & 1U;
}
