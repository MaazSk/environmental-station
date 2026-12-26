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

#include "telemetry_publisher.h"

#include <cmath>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/sys/printk.h>

LOG_MODULE_REGISTER( telemetry_publisher, CONFIG_WEATHER_STATION_LOG_LEVEL );

static constexpr char kClientIdPrefix[] = "envstation-";

// A topic level must not contain the MQTT wildcards; the device id must not
// contain '/' either, or it would split into two levels.
static constexpr bool isValidTopicText( const char* text, bool allowSlash )
{
    for( ; *text != '\0'; ++text )
    {
        if( *text == '+' || *text == '#' || ( !allowSlash && *text == '/' ) )
        {
            return false;
        }
    }
    return true;
}

static_assert( sizeof( CONFIG_MQTT_TOPIC_ROOT ) > 1, "CONFIG_MQTT_TOPIC_ROOT must not be empty" );
static_assert( isValidTopicText( CONFIG_MQTT_TOPIC_ROOT, true ), "CONFIG_MQTT_TOPIC_ROOT must not contain + or #" );
static_assert( isValidTopicText( CONFIG_MQTT_DEVICE_ID, false ), "CONFIG_MQTT_DEVICE_ID must not contain /, + or #" );

// Writes value with two decimals, such as -3.05, using integer formatting
// so the payload doesn't depend on floating point printf support.
static void formatFixed2( float value, char* out, size_t size )
{
    if( !std::isfinite( value ) )
    {
        snprintk( out, size, "null" );
        return;
    }
    const int64_t hundredths = static_cast<int64_t>( std::lround( static_cast<double>( value ) * 100.0 ) );
    const uint64_t magnitude = static_cast<uint64_t>( hundredths < 0 ? -hundredths : hundredths );
    snprintk( out, size, "%s%u.%02u", hundredths < 0 ? "-" : "", static_cast<unsigned int>( magnitude / 100U ),
              static_cast<unsigned int>( magnitude % 100U ) );
}

// Writes value as a decimal integer, or null when the sensor that
// produced it failed this time.
static void formatInt( bool valid, int32_t value, char* out, size_t size )
{
    if( !valid )
    {
        snprintk( out, size, "null" );
        return;
    }
    snprintk( out, size, "%d", static_cast<int>( value ) );
}

TelemetryPublisher::TelemetryPublisher( IMqttClient& mqtt )
        : m_mqtt( mqtt ),
          m_deviceId{},
          m_clientId{},
          m_availabilityTopic{},
          m_telemetryTopic{},
          m_payload{}
{
}

int TelemetryPublisher::initTopics()
{
    int ret = readDeviceId();
    if( ret != TELEMETRY_PUBLISHER_OK )
    {
        return ret;
    }
    return buildTopics();
}

int TelemetryPublisher::publish( const env_data_t& data, int32_t rssiDbm )
{
    // A sensor that failed this time is sent as null rather than as a stale
    // or made-up number, so one broken sensor doesn't hold back the others.
    constexpr float kMissing = NAN;
    char temperature[16];
    char humidity[16];
    char pressure[16];
    char seaLevelPressure[16];
    formatFixed2( data.temperatureHumidityValid ? data.temperature : kMissing, temperature, sizeof( temperature ) );
    formatFixed2( data.temperatureHumidityValid ? data.humidity : kMissing, humidity, sizeof( humidity ) );
    // env_data_t holds pressures in pascals; 1 hPa = 100 Pa.
    formatFixed2( data.pressureValid ? data.pressure / 100.0f : kMissing, pressure, sizeof( pressure ) );
    formatFixed2( data.pressureValid ? data.seaLevelPressure / 100.0f : kMissing, seaLevelPressure,
                  sizeof( seaLevelPressure ) );

    char vocIndex[16];
    char noxIndex[16];
    char vocRaw[16];
    char noxRaw[16];
    formatInt( data.gasValid, data.vocIndex, vocIndex, sizeof( vocIndex ) );
    formatInt( data.gasValid, data.noxIndex, noxIndex, sizeof( noxIndex ) );
    formatInt( data.gasValid, data.voc, vocRaw, sizeof( vocRaw ) );
    formatInt( data.gasValid, data.nox, noxRaw, sizeof( noxRaw ) );

    const int length = snprintk( m_payload, sizeof( m_payload ),
                                 "{\"device_id\":\"%s\","
                                 "\"uptime_s\":%u,"
                                 "\"temperature_c\":%s,"
                                 "\"humidity_pct\":%s,"
                                 "\"pressure_hpa\":%s,"
                                 "\"sea_level_pressure_hpa\":%s,"
                                 "\"voc_index\":%s,"
                                 "\"nox_index\":%s,"
                                 "\"voc_raw\":%s,"
                                 "\"nox_raw\":%s,"
                                 "\"rssi_dbm\":%d}",
                                 m_deviceId, static_cast<unsigned int>( k_uptime_get() / MSEC_PER_SEC ), temperature,
                                 humidity, pressure, seaLevelPressure, vocIndex, noxIndex, vocRaw, noxRaw,
                                 static_cast<int>( rssiDbm ) );
    if( length < 0 || static_cast<size_t>( length ) >= sizeof( m_payload ) )
    {
        LOG_ERR( "Telemetry payload does not fit in %u bytes", static_cast<unsigned int>( sizeof( m_payload ) ) );
        return TELEMETRY_PUBLISHER_PAYLOAD_TOO_LONG;
    }

    int ret = m_mqtt.publish( m_telemetryTopic, m_payload, static_cast<size_t>( length ), MqttQos::AT_LEAST_ONCE,
                              false );
    if( ret != 0 )
    {
        return TELEMETRY_PUBLISHER_PUBLISH_FAILED;
    }
    LOG_DBG( "Published %s", m_payload );
    return TELEMETRY_PUBLISHER_OK;
}

const char* TelemetryPublisher::deviceId() const
{
    return m_deviceId;
}

const char* TelemetryPublisher::clientId() const
{
    return m_clientId;
}

const char* TelemetryPublisher::availabilityTopic() const
{
    return m_availabilityTopic;
}

const char* TelemetryPublisher::telemetryTopic() const
{
    return m_telemetryTopic;
}

int TelemetryPublisher::readDeviceId()
{
    if( sizeof( CONFIG_MQTT_DEVICE_ID ) > 1 )
    {
        const int length = snprintk( m_deviceId, sizeof( m_deviceId ), "%s", CONFIG_MQTT_DEVICE_ID );
        if( length < 0 || static_cast<size_t>( length ) >= sizeof( m_deviceId ) )
        {
            LOG_ERR( "CONFIG_MQTT_DEVICE_ID is longer than %u characters",
                     static_cast<unsigned int>( sizeof( m_deviceId ) - 1 ) );
            return TELEMETRY_PUBLISHER_NO_DEVICE_ID;
        }
        return TELEMETRY_PUBLISHER_OK;
    }

    // The MAC address is burned into each board, so it is unique and
    // survives reflashing.
    struct net_if* iface = net_if_get_default();
    const struct net_linkaddr* mac = ( iface != nullptr ) ? net_if_get_link_addr( iface ) : nullptr;
    if( mac == nullptr || mac->len == 0 || ( mac->len * 2U ) >= sizeof( m_deviceId ) )
    {
        LOG_ERR( "No MAC address to build the MQTT device id from, set CONFIG_MQTT_DEVICE_ID" );
        return TELEMETRY_PUBLISHER_NO_DEVICE_ID;
    }

    for( size_t i = 0; i < mac->len; i++ )
    {
        snprintk( &m_deviceId[i * 2U], sizeof( m_deviceId ) - ( i * 2U ), "%02x",
                  static_cast<unsigned int>( mac->addr[i] ) );
    }
    return TELEMETRY_PUBLISHER_OK;
}

int TelemetryPublisher::buildTopics()
{
    const int clientIdLength = snprintk( m_clientId, sizeof( m_clientId ), "%s%s", kClientIdPrefix, m_deviceId );
    const int availabilityLength = snprintk( m_availabilityTopic, sizeof( m_availabilityTopic ), "%s/%s/availability",
                                             CONFIG_MQTT_TOPIC_ROOT, m_deviceId );
    const int telemetryLength = snprintk( m_telemetryTopic, sizeof( m_telemetryTopic ), "%s/%s/telemetry",
                                          CONFIG_MQTT_TOPIC_ROOT, m_deviceId );

    if( clientIdLength < 0 || static_cast<size_t>( clientIdLength ) >= sizeof( m_clientId ) ||
        availabilityLength < 0 || static_cast<size_t>( availabilityLength ) >= sizeof( m_availabilityTopic ) ||
        telemetryLength < 0 || static_cast<size_t>( telemetryLength ) >= sizeof( m_telemetryTopic ) )
    {
        LOG_ERR( "MQTT topic root or device id is too long" );
        return TELEMETRY_PUBLISHER_TOPIC_TOO_LONG;
    }
    return TELEMETRY_PUBLISHER_OK;
}
