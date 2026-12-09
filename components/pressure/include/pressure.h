#ifndef PRESSURE_H
#define PRESSURE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Validate/pass-through pressure in 0.1 Pa.
 */
uint32_t pressure_normalize_pa_x10(uint32_t press_pa_x10);

#ifdef __cplusplus
}
#endif

#endif /* PRESSURE_H */
