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

int Sgp41::init()
{
    std::array<uint16_t, 3> serialNum;
    serialNum.fill( 0 );
    serialNumber( serialNum );
    LOG_INF( "Serial Number: %d %d %d", serialNum[0], serialNum[1], serialNum[2] );
    if( !executeConditioning() )
    {
        return -1;
    }
    return 0;
}

uint8_t Sgp41::crc( uint16_t inputData, uint8_t len )
{
    LOG_DBG( "Crc in function is: 0x%x", inputData );
    uint8_t data[2] = { ( static_cast<uint8_t>( inputData >> 8 ) ), static_cast<uint8_t>( inputData ) };
    LOG_DBG( "After splitting uint16_t data[0] = 0x%x and data[1]=0x%x", data[0], data[1] );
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
    int err = i2c_write( i2c_dev, command, sizeof( command ), SGP4x_ADDRESS );

    if( err != 0 )
    {
        LOG_ERR( "Unable to send serial number command: %d", err );
        return false;
    }

    k_msleep( 2 );

    err = i2c_read( i2c_dev, readData, sizeof( readData ), SGP4x_ADDRESS );

    if( err != 0 )
    {
        LOG_ERR( "Unable to read serial number: %d", err );
        return false;
    }

    serialNumberData[0] = toUint16( readData[0], readData[1] );
    uint8_t crc_ = readData[2];
    LOG_DBG( "Received CRC is: 0x%X", crc_ );
    if( crc_ != crc( serialNumberData[0], 2 ) )
    {
        LOG_ERR( "CRC Mismatch" );
        serialNumberData.fill( 0 );
        return false;
    }
    LOG_DBG( "CRC1 matched successfully" );
    serialNumberData[1] = toUint16( readData[3], readData[4] );
    crc_ = readData[5];
    LOG_DBG( "Received CRC is: 0x%X", crc_ );
    if( crc_ != crc( serialNumberData[1], 2 ) )
    {
        LOG_ERR( "CRC Mismatch" );
        serialNumberData.fill( 0 );
        return false;
    }
    LOG_DBG( "CRC2 matched successfully" );
    serialNumberData[2] = toUint16( readData[6], readData[7] );
    crc_ = readData[8];
    LOG_DBG( "Received CRC is: 0x%X", crc_ );
    if( crc_ != crc( serialNumberData[2], 2 ) )
    {
        LOG_ERR( "CRC Mismatch" );
        serialNumberData.fill( 0 );
        return false;
    }
    LOG_DBG( "CRC3 matched successfully" );
    return true;
}

uint16_t Sgp41::toUint16( uint8_t msb, uint8_t lsb )
{
    return ( static_cast<uint16_t>( msb ) << 8 ) | lsb;
}

bool Sgp41::executeConditioning()
{
    uint8_t cmdBuf[8] = { 0x26, 0x12, 0x80, 0x00, 0xA2, 0x66, 0x66, 0x93 };
    uint8_t readBuf[3] = { 0 };
    int err = i2c_write( i2c_dev, cmdBuf, sizeof( cmdBuf ), SGP4x_ADDRESS );
    if( err != 0 )
    {
        LOG_ERR( "Unable to send Execute conditioning command, err: %d", err );
        return false;
    }
    k_msleep( 10000 );
    err = i2c_read( i2c_dev, readBuf, sizeof( readBuf ), SGP4x_ADDRESS );
    if( err != 0 )
    {
        LOG_ERR( "Unable to read execute conditioning data, err: %d", err );
        return false;
    }
    uint16_t readData = ( static_cast<uint16_t>( readBuf[0] ) << 8 ) | readBuf[1];
    if( readBuf[2] != crc( readData, 2 ) )
    {
        LOG_ERR( "Signal Conditioning CRC mismatch" );
        // return false;
    }
    return true;
}

bool Sgp41::measure( uint16_t& voc, uint16_t& nox, float temp, float hum )
{
    uint16_t tempTicks = tempToTicks( temp );
    uint16_t humTicks = humidityToTicks( hum );
    uint8_t tempCrc = crc( tempTicks, 2 );
    uint8_t humCrc = crc( humTicks, 2 );
    uint8_t cmdBuf[8] = { 0x26,
                          0x19,
                          static_cast<uint8_t>( tempTicks >> 8 ),
                          static_cast<uint8_t>( tempTicks ),
                          tempCrc,
                          static_cast<uint8_t>( humTicks >> 8 ),
                          static_cast<uint8_t>( humTicks ),
                          humCrc };
    uint8_t readBuf[6] = { 0 };
    int err = i2c_write( i2c_dev, cmdBuf, sizeof( cmdBuf ), SGP4x_ADDRESS );
    if( err != 0 )
    {
        LOG_ERR( "Unable to send Read Voc and Nox command, err: %d", err );
        return false;
    }
    k_msleep( 50 );
    err = i2c_read( i2c_dev, readBuf, sizeof( readBuf ), SGP4x_ADDRESS );
    if( err != 0 )
    {
        LOG_ERR( "Unable to read Voc and Nox value, err: %d", err );
        return false;
    }
    voc = ( static_cast<uint16_t>( readBuf[0] ) << 8 ) | readBuf[1];
    nox = ( static_cast<uint16_t>( readBuf[3] ) << 8 ) | readBuf[4];
    if( readBuf[2] != crc( voc, 2 ) )
    {
        LOG_ERR( "VOC CRC did not match" );
        return false;
    }
    if( readBuf[5] != crc( nox, 2 ) )
    {
        LOG_ERR( "Nox CRC did not match" );
        return false;
    }
    LOG_DBG( "Voc is: %d and Nox is: %d", voc, nox );
    return true;
}

uint16_t Sgp41::tempToTicks( float temp )
{
    return static_cast<uint16_t>( ( ( temp + 45.0f ) * 65535.0f ) / 175.0f );
}

uint16_t Sgp41::humidityToTicks( float hum )
{
    return static_cast<uint16_t>( ( hum * 65535.0f ) / 100.0f );
}