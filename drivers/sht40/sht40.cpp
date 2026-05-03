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


#include "sht40.h"

#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

const char* TAGS = "Sht40 driver";
LOG_MODULE_REGISTER( sht40, CONFIG_WEATHER_STATION_LOG_LEVEL );

constexpr uint8_t SHT4X_CMD_MEASURE_T_H_HIGH_PRECISION = 0xFD; // Measure Temperature and Humidity with High Precision
constexpr uint8_t SHT4X_CMD_MEASURE_T_H_MEDIUM_PRECISION =
    0xF6;                                                     // Measure Temperature and Humidity with Medium Precision
constexpr uint8_t SHT4X_CMD_MEASURE_T_H_LOW_PRECISION = 0xE0; // Measure Temperature and Humidity with Low Precision
constexpr uint8_t SHT4X_CRC_POLYNOMIAL = 0x31;                // CRC polynomial for checksum calculation
constexpr uint8_t CRC8_MSB_MASK = 0x80;                       // Most significant bit mask for CRC calculation
constexpr uint8_t SHT4X_READ_SIZE = 6;  // Number of bytes to read from the sensor (2 for temperature, 1 for temp
                                        // checksum, 2 for humidity, 1 for humidity checksum)
constexpr uint8_t SHT4X_WRITE_SIZE = 1; // Number of bytes to write to the sensor (command byte)
constexpr uint32_t SHT4X_MEASUREMENT_DELAY_MS =
    10; // Delay in milliseconds after sending measurement command before reading data
constexpr uint16_t SHT4X_TICKS_MAX = 65535;        // Maximum tick value for temperature and humidity readings
constexpr float SHT4X_TEMPERATURE_OFFSET = -45.0f; // Minimum temperature in degrees Celsius
constexpr float SHT4X_FULL_SCALE_TEMPERATURE =
    175.0f;                                         // Full scale temperature range in degrees Celsius (from -45 to 175)
constexpr float SHT4X_FULL_SCALE_HUMIDITY = 125.0f; // Full scale humidity range in percentage (from 0 to 100)
constexpr float SHT4X_HUMIDITY_OFFSET = -6.0f;      // Minimum humidity in percentage
constexpr float SHT4X_HUMIDITY_MIN = 0.0f;          // Minimum humidity in percentage
constexpr float SHT4X_HUMIDITY_MAX = 100.0f;        // Maximum humidity in percentage
constexpr uint32_t SHT4X_ADDR = 0x44;

SHT40::SHT40( const struct device* i2c_device ) : i2c_dev(i2c_device)
{
}

int SHT40::init()
{
    if( i2c_dev == nullptr )
    {
        LOG_ERR( "I2C device is null" );
        return -1;
    }
    LOG_DBG( "SHT40 initialized successfully" );
    return 0;
}

int SHT40::read( float& temp, float& hum )
{
    int err = 0;
    if( i2c_dev == nullptr )
    {
        LOG_ERR( "I2C device is null" );
        return -1;
    }
    err = i2c_write( i2c_dev, &SHT4X_CMD_MEASURE_T_H_HIGH_PRECISION, sizeof(SHT4X_CMD_MEASURE_T_H_HIGH_PRECISION), SHT4X_ADDR );
    if( err != 0 )
    {
        LOG_ERR( "I2c write failed with %d", err );
        return -1;
    }
    k_msleep( SHT4X_MEASUREMENT_DELAY_MS );
    uint8_t data[SHT4X_READ_SIZE];
    err = i2c_read( i2c_dev, data, SHT4X_READ_SIZE, SHT4X_ADDR );
    if( err != 0 )
    {
        LOG_ERR( "I2C read failed with %d", err );
        return -1;
    }
    uint8_t dataT[2] = { data[0], data[1] };
    uint8_t dataH[2] = { data[3], data[4] };
    uint8_t checksumT = data[2];
    uint8_t checksumH = data[5];
    uint8_t calcChecksum = crc( dataT, sizeof( dataT ) );
    if( checksumT != calcChecksum )
    {
        LOG_ERR( "Checksum T mismatch Recv CRC = 0x%x and Calc = 0x%x", checksumT, calcChecksum );
        return -1;
    }
    calcChecksum = crc( dataH, sizeof( dataH ) );
    if( checksumH != calcChecksum )
    {
        LOG_ERR( "Checksum H mismatch Recv CRC = 0x%x and Calc = 0x%x", checksumH, calcChecksum );
        return -1;
    }
    uint16_t tTicks = ( data[0] << 8 ) | data[1];
    uint16_t hTicks = ( data[3] << 8 ) | data[4];
    temp = SHT4X_TEMPERATURE_OFFSET +
           ( ( static_cast<float>( tTicks ) / static_cast<float>( SHT4X_TICKS_MAX ) ) * SHT4X_FULL_SCALE_TEMPERATURE );
    hum = SHT4X_HUMIDITY_OFFSET +
          ( ( static_cast<float>( hTicks ) / static_cast<float>( SHT4X_TICKS_MAX ) ) * SHT4X_FULL_SCALE_HUMIDITY );
    if( hum < SHT4X_HUMIDITY_MIN )
    {
        hum = SHT4X_HUMIDITY_MIN;
    }
    else if( hum > SHT4X_HUMIDITY_MAX )
    {
        hum = SHT4X_HUMIDITY_MAX;
    }
    LOG_DBG( "Reading temperature and humidity" );

    return 0;
}

uint8_t SHT40::crc( uint8_t* data, uint8_t len )
{
    uint8_t crc = 0xFF;
    for( uint8_t i = 0; i < len; i++ )
    {
        crc ^= data[i];
        for( uint8_t j = 0; j < 8; j++ )
        {
            if( crc & CRC8_MSB_MASK )
            {
                crc = ( crc << 1 ) ^ SHT4X_CRC_POLYNOMIAL;
            }
            else
            {
                crc <<= 1;
            }
        }
    }
    return crc;
}