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

#include "bmp280.h"

#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>
#include <cmath>

LOG_MODULE_REGISTER( bmp280, LOG_LEVEL_DBG );

// 0xF9, 0xF8, 0xF7 read only       Pressure coordinates
// 0xE0             write only      Reset registers         write 0xB6 to complete reset
// 0xD0             Read only       chip id                 Should be 0x58
// 0xA1 - 0x88      Read only       Calibration
// 0xF5             Read and write  Config
// 0xF4             Read and write  Ctrl meas               Bit 5-7 controls oversampling of temperature data   Unused
// in our scenario
//                                                          Bit 2-4 Controls oversampling of pressure data      Set to
//                                                          111 Bit 0-1 Power mode of device
// F3               Read only   Bit3 and Bit0               Status register  Bit3 is 1 whenever a conversion is running
//                                                          and back to 0 when the results are transferred to data
//                                                          registers
//

// bmp280_constants.h or top of .cpp
namespace bmp280
{
    // =========================
    // Register addresses
    // =========================
    namespace reg
    {
        constexpr uint8_t ADDRESS = 0x76;
        constexpr uint8_t RESET = 0xE0;
        constexpr uint8_t CHIP_ID = 0xD0;
        constexpr uint8_t TEMP_MSB = 0xFA;
        constexpr uint8_t CTRL_MEAS = 0xF4;
        constexpr uint8_t CALIB_START = 0x88;
        constexpr uint8_t CALIB_END = 0x9F;
    }

    // =========================
    // Fixed values
    // =========================
    namespace val
    {
        constexpr uint8_t CHIP_ID = 0x58;
        constexpr uint8_t BME_CHIP_ID = 0x60;
        constexpr uint8_t RESET = 0xB6;
    }

    // =========================
    // Oversampling settings
    // =========================
    namespace osrs
    {
        constexpr uint8_t PRESS_X16 = 0b111;
        constexpr uint8_t PRESS_X1 = 0b001;
        constexpr uint8_t PRESS_SKIP = 0b000;

        constexpr uint8_t TEMP_X16 = 0b111;
        constexpr uint8_t TEMP_X1 = 0b001;
        constexpr uint8_t TEMP_SKIP = 0b000;
    }

    // =========================
    // Power modes
    // =========================
    namespace mode
    {
        constexpr uint8_t SLEEP = 0b00;
        constexpr uint8_t FORCED = 0b01;
        constexpr uint8_t NORMAL = 0b11;
    }

    // =========================
    // Data extraction (ADC)
    // =========================
    namespace adc
    {
        constexpr uint8_t SHIFT_MSB = 12;
        constexpr uint8_t SHIFT_LSB = 4;
        constexpr uint8_t SHIFT_XLSB = 4;
    }

    // =========================
    // Compensation scaling
    // =========================
    namespace comp
    {
        constexpr uint8_t SHIFT_1 = 3;
        constexpr uint8_t SHIFT_2 = 4;
        constexpr uint8_t SHIFT_3 = 11;
        constexpr uint8_t SHIFT_4 = 12;
        constexpr uint8_t SHIFT_5 = 14;
        constexpr uint8_t SHIFT_TEMP_FINAL = 8;

        constexpr int32_t TEMP_MULTIPLIER = 5;
        constexpr int32_t TEMP_OFFSET = 128;
        constexpr float TEMP_DIVISOR = 100.0f;
    }
}

BMP280::BMP280( const struct device* i2c_device )
        : i2c_dev( i2c_device )
{
    reset();
    k_msleep( 10 );

    uint8_t chipId = id();

    if( chipId == bmp280::val::BME_CHIP_ID )
    {
        LOG_DBG( "BME280 detected" );
    }
    else if( chipId == bmp280::val::CHIP_ID )
    {
        LOG_DBG( "BMP280 detected" );
    }
    else
    {
        LOG_ERR( "Unknown Device: 0x%x", chipId );
    }

    calibration();
    k_msleep( 5 );

    ctrlMeas();
}

void BMP280::reset()
{
    uint8_t buf[2] = { bmp280::reg::RESET, bmp280::val::RESET };

    int err = write( buf, sizeof( buf ), bmp280::reg::ADDRESS );

    if( err )
    {
        LOG_ERR( "Unable to Reset err: %d", err );
    }
}

int BMP280::id()
{
    uint8_t reg = bmp280::reg::CHIP_ID;
    uint8_t chipId = 0;

    int err = i2c_write_read( i2c_dev, bmp280::reg::ADDRESS, &reg, 1, &chipId, 1 );

    if( err )
    {
        LOG_ERR( "Unable to read ID err: %d", err );
        return err;
    }

    LOG_INF( "Chip id is: 0x%x", chipId );
    return chipId;
}

int BMP280::pressure( float& pressure )
{
    int err;

    return 0;
}

int BMP280::temperature( float& tempera )
{
    uint8_t reg = bmp280::reg::TEMP_MSB;
    uint8_t temp[3] = { 0 };

    int err = i2c_write_read( i2c_dev, bmp280::reg::ADDRESS, &reg, 1, temp, 3 );
    if( err )
    {
        LOG_ERR( "Unable to read temperature, err: %d", err );
        return err;
    }

    uint32_t adcT = ( (uint32_t)temp[0] << bmp280::adc::SHIFT_MSB ) | ( (uint32_t)temp[1] << bmp280::adc::SHIFT_LSB ) |
                    ( (uint32_t)temp[2] >> bmp280::adc::SHIFT_XLSB );

    int32_t var1 = ( ( ( ( adcT >> bmp280::comp::SHIFT_1 ) - ( (int32_t)digT1 << 1 ) ) ) * (int32_t)digT2 ) >>
                   bmp280::comp::SHIFT_3;

    int32_t var2 = ( ( ( ( ( adcT >> bmp280::comp::SHIFT_2 ) - (int32_t)digT1 ) *
                         ( ( adcT >> bmp280::comp::SHIFT_2 ) - (int32_t)digT1 ) ) >>
                       bmp280::comp::SHIFT_4 ) *
                     (int32_t)digT3 ) >>
                   bmp280::comp::SHIFT_5;

    tFine = var1 + var2;

    tempera =
        ( ( tFine * bmp280::comp::TEMP_MULTIPLIER + bmp280::comp::TEMP_OFFSET ) >> bmp280::comp::SHIFT_TEMP_FINAL ) /
        bmp280::comp::TEMP_DIVISOR;

    LOG_INF( "adcT = %u", adcT );
    LOG_INF( "t_fine = %d", tFine );
    LOG_INF( "Temperature is: %f", tempera );
    return 0;
}

int BMP280::calibration()
{
    uint8_t reg = bmp280::reg::CALIB_START;
    uint8_t buf[24] = { 0 };

    int err = i2c_write_read( i2c_dev, bmp280::reg::ADDRESS, &reg, 1, buf, sizeof( buf ) );

    if( err )
    {
        LOG_ERR( "Unable to read calibration data err: %d", err );
        return err;
    }
    digT1 = ( buf[1] << 8 ) | buf[0];
    digT2 = ( buf[3] << 8 ) | buf[2];
    digT3 = ( buf[5] << 8 ) | buf[4];
    digP1 = ( buf[7] << 8 ) | buf[6];
    digP2 = ( buf[9] << 8 ) | buf[8];
    digP3 = ( buf[11] << 8 ) | buf[10];
    digP4 = ( buf[13] << 8 ) | buf[12];
    digP5 = ( buf[15] << 8 ) | buf[14];
    digP6 = ( buf[17] << 8 ) | buf[16];
    digP7 = ( buf[19] << 8 ) | buf[18];
    digP8 = ( buf[21] << 8 ) | buf[20];
    digP9 = ( buf[23] << 8 ) | buf[22];

    LOG_DBG( "digT1= 0x%x", digT1 );
    LOG_DBG( "digT2= 0x%x", digT2 );
    LOG_DBG( "digT3= 0x%x", digT3 );
    LOG_DBG( "digP1= 0x%x", digP1 );
    LOG_DBG( "digP2= 0x%x", digP2 );
    LOG_DBG( "digP3= 0x%x", digP3 );
    LOG_DBG( "digP4= 0x%x", digP4 );
    LOG_DBG( "digP5= 0x%x", digP5 );
    LOG_DBG( "digP6= 0x%x", digP6 );
    LOG_DBG( "digP7= 0x%x", digP7 );
    LOG_DBG( "digP8= 0x%x", digP8 );
    LOG_DBG( "digP9= 0x%x", digP9 );
    return 0;
}
int BMP280::configure()
{
    int err;

    return 0;
}

int BMP280::read( uint8_t* buf, uint32_t numBytes, uint16_t addr )
{
    return i2c_read( i2c_dev, buf, numBytes, addr );
}

int BMP280::write( const uint8_t* buf, uint32_t numBytes, uint16_t addr )
{
    return i2c_write( i2c_dev, buf, numBytes, addr );
}

int BMP280::ctrlMeas()
{
    uint8_t ctrl = ( bmp280::osrs::TEMP_X1 << 5 ) | ( bmp280::osrs::PRESS_X16 << 2 ) | ( bmp280::mode::NORMAL );

    uint8_t buf[2] = { bmp280::reg::CTRL_MEAS, ctrl };

    int err = i2c_write( i2c_dev, buf, sizeof( buf ), bmp280::reg::ADDRESS );

    if( err )
    {
        LOG_ERR( "Unable to write CTRL_MEAS, err: %d", err );
        return err;
    }

    return 0;
}