#include "humidity.h"

uint16_t humidity_clamp_x100(uint16_t rh_x100)
{
    return (rh_x100 > 10000U) ? 10000U : rh_x100;
}
