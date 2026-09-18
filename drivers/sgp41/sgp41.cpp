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

#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <span>

#include "sgp41.h"

LOG_MODULE_REGISTER( sgp41, CONFIG_WEATHER_STATION_LOG_LEVEL );

constexpr uint8_t CRC8_MSB_MASK = 0x80;        // Most significant bit mask for CRC calculation
constexpr uint8_t SGP4X_CRC_POLYNOMIAL = 0x31; // CRC polynomial for checksum calculation
constexpr uint8_t SGP4x_ADDRESS = 0x59;

Sgp41::Sgp41( const struct device* i2c_device )
        : i2c_dev( i2c_device )
{
}

uint8_t Sgp41::crc( uint16_t inputData, uint8_t len )
{
    uint8_t data[2] = { ( static_cast<uint8_t>( inputData >> 8 ) ), static_cast<uint8_t>( inputData ) };
    uint8_t crc = 0xFF;
    for( uint8_t i = 0; i < len; i++ )
    {
        crc ^= data[i];
        for( uint8_t j = 0; j < 8; j++ )
        {
            if( crc & CRC8_MSB_MASK )
            {
                crc = ( crc << 1 ) ^ SGP4X_CRC_POLYNOMIAL;
            }
            else
            {
                crc <<= 1;
            }
        }
    }
    return crc;
}

bool Sgp41::serialNumber( std::array<uint16_t, 3>& serialNumberData )
{
    uint8_t command[] = { 0x36, 0x82 };
    uint8_t readData[9] = { 0 };
    int err = i2c_write_read( i2c_dev, SGP4x_ADDRESS, command, sizeof( command ), readData, sizeof( readData ) );
    if( err != 0 )
    {
        LOG_ERR( "Unable to read SGP4x serial number" );
        return false;
    }

    serialNumberData[0] = toUint16( readData[0], readData[1] );
    uint8_t crc_ = readData[2];
    if( crc_ != crc( serialNumberData[0], 2 ) )
    {
        LOG_ERR( "CRC Mismatch" );
        serialNumberData.fill( 0 );
        return false;
    }
    serialNumberData[1] = toUint16( readData[3], readData[4] );
    crc_ = readData[5];
    if( crc_ != crc( serialNumberData[1], 2 ) )
    {
        LOG_ERR( "CRC Mismatch" );
        serialNumberData.fill( 0 );
        return false;
    }
    serialNumberData[2] = toUint16( readData[6], readData[7] );
    crc_ = readData[8];
    if( crc_ != crc( serialNumberData[2], 2 ) )
    {
        LOG_ERR( "CRC Mismatch" );
        serialNumberData.fill( 0 );
        return false;
    }
}

uint16_t Sgp41::toUint16( uint8_t msb, uint8_t lsb )
{
    return ( static_cast<uint16_t>( msb ) << 8 ) | lsb;
}