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

#include <zephyr/logging/log.h>

#include "env_sensor.h"

// const char* TAGS = "ENV Sensor";
LOG_MODULE_REGISTER( env_sensor, CONFIG_WEATHER_STATION_LOG_LEVEL );

EnvSensor::EnvSensor( const struct device* i2c_dev )
        : sht40( i2c_dev ),
          m_bmp280( i2c_dev ),
          m_sgp41( i2c_dev )
{
}

int EnvSensor::init()
{
    GasIndexAlgorithm_init( &m_vocParams, GasIndexAlgorithm_ALGORITHM_TYPE_VOC );
    GasIndexAlgorithm_init( &m_noxParams, GasIndexAlgorithm_ALGORITHM_TYPE_NOX );
    int ret = sht40.init();
    if( ret != 0 )
    {
        LOG_ERR( "Unable to initialize SHT40" );
        return ret;
    }

    ret = m_bmp280.init();
    if( ret != 0 )
    {
        LOG_ERR( "Unable to initialize BMP280 err: %d", ret );
        return ret;
    }
    ret = m_sgp41.init();
    if( ret != 0 )
    {
        LOG_ERR( "Unable to initialize SGP41 err: %d", ret );
        return ret;
    }

    return 0;
}

EnvSensorError EnvSensor::read( env_data_t& data )
{
    EnvSensorError status = ENV_SENSOR_OK;
    int ret = sht40.read( data.temperature, data.humidity );
    if( ret != 0 )
    {
        LOG_ERR( "Unable to get SHT4X values err: %d", ret );
        status = ENV_SENSOR_SHT40_ERROR;
    }

    ret = m_bmp280.pressure( data.pressure );
    if( ret != 0 )
    {
        LOG_ERR( "Unable to get BMP280 values err: %d", ret );
        status = ENV_SENSOR_BMP280_ERROR;
    }
    data.seaLevelPressure = m_bmp280.seaLevelPressure( data.pressure );

    if( !m_sgp41.measure( data.voc, data.nox, data.temperature, data.humidity ) )
    {
        LOG_ERR( "Unable to get VOC and Nox values" );
        status = ENV_SENSOR_SGP41_ERROR;
    }
    int32_t voc_index_value;
    int32_t nox_index_value;
    GasIndexAlgorithm_process( &m_vocParams, data.voc, &voc_index_value );
    GasIndexAlgorithm_process( &m_noxParams, data.nox, &nox_index_value );
    LOG_INF( "Voc value: %d and Nox value: %d", voc_index_value, nox_index_value );

    return status;
}
