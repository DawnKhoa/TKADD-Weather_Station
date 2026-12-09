#ifndef HUMIDITY_H
#define HUMIDITY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Clamp relative humidity to valid physical range [0, 10000] (0.01 %RH).
 */
uint16_t humidity_clamp_x100(uint16_t rh_x100);

#ifdef __cplusplus
}
#endif

#endif /* HUMIDITY_H */
