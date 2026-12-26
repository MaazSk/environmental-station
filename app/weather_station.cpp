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

#if defined( CONFIG_LED_MATRIX )
#define WS_DISPLAY_NODE DT_ALIAS( env_display )
// The MAX7219 reads each command as an address byte then a value byte,
// most significant bit first, on the rising clock edge (SPI mode 0).
static const struct spi_dt_spec wsDisplaySpi =
    SPI_DT_SPEC_GET( WS_DISPLAY_NODE, SPI_OP_MODE_MASTER | SPI_WORD_SET( 8 ) | SPI_TRANSFER_MSB );
static constexpr uint8_t kDisplayModules = DT_PROP( WS_DISPLAY_NODE, num_cascading );
static constexpr uint8_t kDisplayIntensity = DT_PROP( WS_DISPLAY_NODE, intensity );
#endif

#if defined( CONFIG_MQTT_LIB )
// An uptime every reading is past, so the first reading goes out as soon
// as MQTT connects; later ones follow CONFIG_MQTT_PUBLISH_INTERVAL_SEC.
static constexpr int64_t kPublishFirstReadingAtOnceMs = 0;
static constexpr int64_t kPublishIntervalMs = static_cast<int64_t>( CONFIG_MQTT_PUBLISH_INTERVAL_SEC ) * MSEC_PER_SEC;
#endif

WeatherStation::WeatherStation()
        : m_envSensor( wsI2cDevice )
#if defined( CONFIG_WIFI )
          ,
          m_wifiConnection(),
          m_wifi( m_wifiConnection ),
          m_wifiWasConnected( false )
#endif
#if defined( CONFIG_MQTT_LIB )
          ,
          m_mqttConnection(),
          m_mqtt( m_mqttConnection ),
          m_telemetry( m_mqtt ),
          m_nextPublishMs( kPublishFirstReadingAtOnceMs )
#endif
#if defined( CONFIG_LED_MATRIX )
          ,
          m_max7219Matrix( wsDisplaySpi, kDisplayModules, kDisplayIntensity ),
          m_ledMatrix( m_max7219Matrix ),
          m_textScroller( m_ledMatrix ),
          m_envDisplay( m_textScroller ),
          m_ledMatrixReady( false )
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

#if defined( CONFIG_LED_MATRIX )
    // Started first, so the display greets the user while WiFi connects.
    // A display problem is logged but never stops the readings.
    initLedMatrix();
#endif

    int ret = m_envSensor.init();
    if( ret != 0 )
    {
        LOG_WRN( "Environmental sensors failed to initialize, continuing without them err: %d", ret );
    }

#if defined( CONFIG_WIFI )
    // WiFi problems are logged but never stop the sensor readings, and vice versa.
    initWifi();
#endif

#if defined( CONFIG_MQTT_LIB )
    // MQTT connects in the background once the network is up, so this
    // never blocks the sensor readings.
    initMqtt();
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

#if defined( CONFIG_MQTT_LIB )
void WeatherStation::initMqtt()
{
    int ret = m_telemetry.initTopics();
    if( ret != 0 )
    {
        LOG_ERR( "Unable to set up MQTT topics err: %d", ret );
        return;
    }

    ret = m_mqtt.init( m_telemetry.clientId(), m_telemetry.availabilityTopic() );
    if( ret != 0 )
    {
        LOG_ERR( "Unable to initialize MQTT err: %d", ret );
        return;
    }
    LOG_INF( "MQTT telemetry topic: %s", m_telemetry.telemetryTopic() );

    ret = m_mqtt.connect();
    if( ret != 0 )
    {
        LOG_WRN( "MQTT is not started err: %d", ret );
    }
}

void WeatherStation::publishTelemetryIfDue( const env_data_t& data )
{
    // Stays due while offline, so the first reading after (re)connecting
    // goes out at once, then every CONFIG_MQTT_PUBLISH_INTERVAL_SEC.
    if( !m_mqtt.isConnected() )
    {
        // A reading sent just before the connection dropped may never have
        // reached the broker, so send a fresh one as soon as it's back.
        m_nextPublishMs = kPublishFirstReadingAtOnceMs;
        return;
    }
    const int64_t now = k_uptime_get();
    if( now < m_nextPublishMs )
    {
        return;
    }

    int32_t rssi = 0;
#if defined( CONFIG_WIFI )
    wifi_status_t wifiStatus{};
    if( m_wifi.status( wifiStatus ) == 0 )
    {
        rssi = wifiStatus.rssi;
    }
#endif

    int ret = m_telemetry.publish( data, rssi );
    if( ret != 0 )
    {
        LOG_WRN( "Unable to publish telemetry err: %d", ret );
    }
    m_nextPublishMs = now + kPublishIntervalMs;
}
#endif

#if defined( CONFIG_LED_MATRIX )
void WeatherStation::initLedMatrix()
{
    int ret = m_ledMatrix.init();
    if( ret != 0 )
    {
        LOG_ERR( "Unable to initialize LED matrix err: %d", ret );
        return;
    }
    m_envDisplay.showWelcome();
    ret = m_textScroller.start();
    if( ret != 0 )
    {
        LOG_ERR( "Unable to start LED matrix scrolling err: %d", ret );
        return;
    }
    m_ledMatrixReady = true;
    LOG_INF( "LED matrix ready, %u columns", m_ledMatrix.width() );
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

#if defined( CONFIG_MQTT_LIB )
        // Publish whatever the working sensors read; a failed sensor's
        // fields go out as null instead of holding back the whole reading.
        if( env_data.temperatureHumidityValid || env_data.pressureValid || env_data.gasValid )
        {
            publishTelemetryIfDue( env_data );
        }
#endif

#if defined( CONFIG_LED_MATRIX )
        // Shows whatever the working sensors read; the display thread
        // picks it up at the start of its next round.
        if( m_ledMatrixReady )
        {
            m_envDisplay.show( env_data );
        }
#endif

#if defined( CONFIG_WIFI )
        logWifiChange();
#endif

        k_msleep( 1000 );
    }
}
