#include "temperature.h"

int16_t temperature_combine_x100(int16_t aht20_c_x100, bool aht_ok,
                                 int16_t bmp280_c_x100, bool bmp_ok)
{
    if (aht_ok && bmp_ok) {
        return (int16_t)(((int32_t)aht20_c_x100 + (int32_t)bmp280_c_x100) / 2);
    }
    if (aht_ok) {
        return aht20_c_x100;
    }
    if (bmp_ok) {
        return bmp280_c_x100;
    }
    return 0;
}
