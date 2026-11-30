#ifndef DCD_DWC2_DIAG_H_
#define DCD_DWC2_DIAG_H_

#include <stdint.h>

uint32_t dcd_dwc2_diag_rx_fifo_words(uint8_t rhport);
uint32_t dcd_dwc2_diag_take_iso_out_drops(void);
uint32_t dcd_dwc2_diag_take_incomplete_periodic_out(void);

#endif
