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

#include "../models/env_data.h"
#include "weather_station.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER( weather_station, CONFIG_WEATHER_STATION_LOG_LEVEL );

const struct device* wsI2cDevice = DEVICE_DT_GET( DT_ALIAS( env_i2c ) );

WeatherStation::WeatherStation()
        : m_envSensor( wsI2cDevice )
#if defined( CONFIG_WIFI )
          ,
          m_wifiConnection(),
          m_wifi( m_wifiConnection ),
          m_wifiWasConnected( false )
#endif
{
}

int WeatherStation::init()
{
    if( !device_is_ready( wsI2cDevice ) )
    {
        LOG_ERR( "I2C device not ready" );
        return -ENODEV;
    }
#if ( CONFIG_CHECK_I2C_ADDRESS == 1 )
    for( uint8_t addr = 0; addr < 128; addr++ )
    {
        if( i2c_write( wsI2cDevice, NULL, 0, addr ) == 0 )
        {
            LOG_INF( "Found device at 0x%02X", addr );
        }
    }
#endif
    LOG_DBG( "Device is ready to use" );
    int ret = m_envSensor.init();
    if( ret != 0 )
    {
        LOG_WRN( "Environmental sensors failed to initialize, continuing without them err: %d", ret );
    }

#if defined( CONFIG_WIFI )
    // WiFi problems are logged but never stop the sensor readings, and vice versa.
    initWifi();
#endif
    return ret;
}

#if defined( CONFIG_WIFI )
void WeatherStation::initWifi()
{
    int ret = m_wifi.init();
    if( ret != 0 )
    {
        LOG_ERR( "Unable to initialize WiFi err: %d", ret );
        return;
    }

    ret = m_wifi.connect();
    if( ret != 0 )
    {
        LOG_WRN( "WiFi is not connected yet err: %d", ret );
    }
    logWifiChange();
}

void WeatherStation::logWifiChange()
{
    bool connected = m_wifi.isConnected();
    if( connected == m_wifiWasConnected )
    {
        return;
    }
    m_wifiWasConnected = connected;

    if( connected )
    {
        wifi_status_t status{};
        m_wifi.status( status );
        LOG_INF( "WiFi up, IP = %s, RSSI = %d dBm", status.ipv4, status.rssi );
    }
    else
    {
        LOG_WRN( "WiFi down" );
    }
}
#endif

void WeatherStation::run()
{
    env_data_t env_data{};
    while( 1 )
    {
        int ret = m_envSensor.read( env_data );
        if( ret == 0 )
        {
            LOG_INF( "Temp = %.2f °C, Humidity = %.2f %%, Pressure = %.2f hPa, Sea Level Pressure = %.2f hPa\r\n"
                     "VOC = %d, VOC Index = %d,"
                     "Nox = %d, Nox Index = %d",
                     (double)env_data.temperature, (double)env_data.humidity, (double)env_data.pressure / 100.0,
                     (double)env_data.seaLevelPressure / 100.0, env_data.voc, env_data.vocIndex, env_data.nox,
                     env_data.noxIndex );
        }
        else
        {
            LOG_ERR( "Unable to read environmental data err: %d", ret );
        }

#if defined( CONFIG_WIFI )
        logWifiChange();
#endif

        k_msleep( 1000 );
    }
}
