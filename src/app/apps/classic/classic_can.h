#ifndef CLASSIC_CAN_H
#define CLASSIC_CAN_H

#include <stdbool.h>
#include <stdint.h>

/*
 * AK512 Classic CAN diagnostic service (500 kbit/s, CAN FD/BRS disabled).
 *
 * The service is fail-safe OFF at boot. The Classic console owns the runtime
 * switch (*cc0100 / *cc0101 / *cc0102), while the Classic app calls classic_can_service()
 * from its ordinary foreground service hook.
 */
void classic_can_init_off(void);
bool classic_can_is_supported(void);
bool classic_can_enable(bool periodic_tx_enabled);
bool classic_can_disable(void);
bool classic_can_is_enabled(void);
void classic_can_set_periodic_tx_enabled(bool enabled);
bool classic_can_periodic_tx_enabled(void);
bool classic_can_set_tx_id(uint16_t id);
uint16_t classic_can_tx_id(void);
bool classic_can_set_rx_id(uint16_t id);
uint16_t classic_can_rx_id(void);
void classic_can_print_status(void);
void classic_can_service(void);

#endif /* CLASSIC_CAN_H */
