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

#include "env_sensor.h"
#include <zephyr/logging/log.h>

// const char* TAGS = "ENV Sensor";
LOG_MODULE_REGISTER( env_sensor, CONFIG_WEATHER_STATION_LOG_LEVEL );

EnvSensor::EnvSensor( const struct device* i2c_dev )
        : sht40( i2c_dev ),
          m_bmp280( i2c_dev )
{
}

int EnvSensor::init()
{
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

    return 0;
}

int EnvSensor::read( env_data_t& data )
{
    float temp, hum;
    float pressure;

    int ret = sht40.read( temp, hum );
    if( ret != 0 )
    {
        LOG_ERR( "Unable to get SHT4X values err: %d", ret );
        return ret;
    }
    float t = 0;
    ret = m_bmp280.temperature( t );
    if( ret != 0 )
    {
        LOG_ERR( "Unable to get BMP280 temperature err: %d", ret );
        return ret;
    }

    ret = m_bmp280.pressure( pressure );
    if( ret != 0 )
    {
        LOG_ERR( "Unable to get BMP280 values err: %d", ret );
        return ret;
    }
    data.seaLevelPressure = m_bmp280.seaLevelPressure( pressure );
    LOG_INF( "Sea Level pressure is: %f", data.seaLevelPressure );

    // Fill model
    data.temperature = temp;
    data.humidity = hum;
    data.pressure = pressure;

    return 0;
}
