/*
 * MIT License
 *
 * Copyright (c) 2026 Maaz Sk
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#pragma once

#include "../drivers/bmp280/bmp280.h"
#include "../drivers/sgp41/sgp41.h"
#include "../drivers/sht40/sht40.h"
#include "../interfaces/ienv_sensor.h"
#include "../sensirion_gas_index_algorithm/sensirion_gas_index_algorithm.h"

#include <zephyr/device.h>

enum EnvSensorError
{
    ENV_SENSOR_OK = 0,
    ENV_SENSOR_SHT40_ERROR = -1,
    ENV_SENSOR_BMP280_ERROR = -2,
    ENV_SENSOR_SGP41_ERROR = -3,
    ENV_SENSOR_PM_ERROR = -4,
};

class EnvSensor final
{
  public:
    EnvSensor( const struct device* i2c_dev );

    int init();
    EnvSensorError read( env_data_t& data );

  private:
    SHT40 sht40;
    BMP280 m_bmp280;
    Sgp41 m_sgp41;
    GasIndexAlgorithmParams m_vocParams;
    GasIndexAlgorithmParams m_noxParams;
};
