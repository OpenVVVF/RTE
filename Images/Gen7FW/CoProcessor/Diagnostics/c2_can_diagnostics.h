#ifndef C2_CAN_DIAGNOSTICS_H
#define C2_CAN_DIAGNOSTICS_H

#include <stdint.h>

typedef struct {
    uint32_t requests;
    uint32_t rx_main[2];
    uint32_t tx_reply[2];
    uint32_t tx_beacon[2];
    uint8_t active;
    uint8_t started[2];
} C2CanDiagnosticsStatus;

void C2CanDiagnostics_Request(void);
void C2CanDiagnostics_Update(void);
void C2CanDiagnostics_GetStatus(C2CanDiagnosticsStatus *status);

#endif
