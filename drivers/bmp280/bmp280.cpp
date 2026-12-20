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

#include <errno.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <cmath>

LOG_MODULE_REGISTER( bmp280, CONFIG_WEATHER_STATION_LOG_LEVEL );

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
        constexpr uint8_t PRESS_MSB = 0xF7;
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
        namespace temp
        {
            constexpr uint8_t SHIFT_1 = 3;
            constexpr uint8_t SHIFT_2 = 4;
            constexpr uint8_t SHIFT_3 = 11;
            constexpr uint8_t SHIFT_4 = 12;
            constexpr uint8_t SHIFT_5 = 14;
            constexpr uint8_t SHIFT_FINAL = 8;

            constexpr int32_t MULTIPLIER = 5;
            constexpr int32_t OFFSET = 128;
            constexpr float DIVISOR = 100.0f;
        }

        namespace press
        {
            constexpr int32_t T_FINE_OFFSET = 128000;

            constexpr int64_t SHIFT_17 = 17;
            constexpr int64_t SHIFT_35 = 35;
            constexpr int64_t SHIFT_8 = 8;
            constexpr int64_t SHIFT_12 = 12;
            constexpr int64_t SHIFT_47 = 47;
            constexpr int64_t SHIFT_33 = 33;
            constexpr int64_t SHIFT_31 = 31;
            constexpr int64_t SHIFT_13 = 13;
            constexpr int64_t SHIFT_25 = 25;
            constexpr int64_t SHIFT_19 = 19;
            constexpr int64_t SHIFT_4 = 4;

            constexpr int32_t DIVISOR = 256;
        }
    }

    namespace raw
    {
        constexpr int32_t ADC_PRES_OFFSET = 1048576; // 2^20
    }
}

BMP280::BMP280( const struct device* i2c_device, float altitude )
        : i2c_dev( i2c_device ),
          m_altitude( altitude )
{
    LOG_DBG( "Sea level altitude is: %f", (double)m_altitude );
}

int BMP280::init()
{
    int ret = reset();
    if( ret != 0 )
    {
        return ret;
    }
    k_msleep( 10 );

    int chipId = id();
    if( chipId < 0 )
    {
        return chipId;
    }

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
        return -ENODEV;
    }

    ret = calibration();
    if( ret != 0 )
    {
        return ret;
    }
    k_msleep( 5 );

    return ctrlMeas();
}

int BMP280::reset()
{
    uint8_t buf[2] = { bmp280::reg::RESET, bmp280::val::RESET };

    int err = write( buf, sizeof( buf ), bmp280::reg::ADDRESS );

    if( err )
    {
        LOG_ERR( "Unable to Reset err: %d", err );
        return err;
    }

    return 0;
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

    LOG_DBG( "Chip id is: 0x%x", chipId );
    return chipId;
}

int BMP280::pressure( float& pressure )
{
    float temperature = 0.0f;
    int err = this->temperature( temperature );
    if( err != 0 )
    {
        LOG_ERR( "Unable to update t_fine before pressure read, err: %d", err );
        return err;
    }
    uint8_t reg = bmp280::reg::PRESS_MSB;
    uint8_t data[3];

    err = i2c_write_read( i2c_dev, bmp280::reg::ADDRESS, &reg, sizeof( reg ), data, sizeof( data ) );
    if( err != 0 )
    {
        LOG_ERR( "Unable to get Pressure value, err: %d", err );
        return err;
    }
    uint32_t adcP = ( (uint32_t)data[0] << bmp280::adc::SHIFT_MSB ) | ( (uint32_t)data[1] << bmp280::adc::SHIFT_LSB ) |
                    ( (uint32_t)data[2] >> bmp280::adc::SHIFT_XLSB );

    int64_t var1, var2, p;

    var1 = ( (int64_t)m_tFine ) - bmp280::comp::press::T_FINE_OFFSET;

    var2 = var1 * var1 * (int64_t)m_digP6;
    var2 += ( var1 * (int64_t)m_digP5 ) << bmp280::comp::press::SHIFT_17;
    var2 += ( (int64_t)m_digP4 ) << bmp280::comp::press::SHIFT_35;

    var1 = ( ( var1 * var1 * (int64_t)m_digP3 ) >> bmp280::comp::press::SHIFT_8 ) +
           ( ( var1 * (int64_t)m_digP2 ) << bmp280::comp::press::SHIFT_12 );

    var1 = ( ( ( ( (int64_t)1 ) << bmp280::comp::press::SHIFT_47 ) + var1 ) * (int64_t)m_digP1 ) >>
           bmp280::comp::press::SHIFT_33;

    if( var1 == 0 )
    {
        return -1;
    }

    p = bmp280::raw::ADC_PRES_OFFSET - adcP;

    p = ( ( ( p << bmp280::comp::press::SHIFT_31 ) - var2 ) * 3125 ) / var1;

    var1 = ( (int64_t)m_digP9 * ( p >> bmp280::comp::press::SHIFT_13 ) * ( p >> bmp280::comp::press::SHIFT_13 ) ) >>
           bmp280::comp::press::SHIFT_25;

    var2 = ( (int64_t)m_digP8 * p ) >> bmp280::comp::press::SHIFT_19;

    p = ( ( p + var1 + var2 ) >> bmp280::comp::press::SHIFT_8 ) +
        ( ( (int64_t)m_digP7 ) << bmp280::comp::press::SHIFT_4 );

    pressure = (float)p / bmp280::comp::press::DIVISOR;
    LOG_DBG( "Pressure is: %f", (double)pressure );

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

    int32_t var1 = ( ( ( ( adcT >> bmp280::comp::temp::SHIFT_1 ) - ( (int32_t)m_digT1 << 1 ) ) ) * (int32_t)m_digT2 ) >>
                   bmp280::comp::temp::SHIFT_3;

    int32_t var2 = ( ( ( ( ( adcT >> bmp280::comp::temp::SHIFT_2 ) - (int32_t)m_digT1 ) *
                         ( ( adcT >> bmp280::comp::temp::SHIFT_2 ) - (int32_t)m_digT1 ) ) >>
                       bmp280::comp::temp::SHIFT_4 ) *
                     (int32_t)m_digT3 ) >>
                   bmp280::comp::temp::SHIFT_5;

    m_tFine = var1 + var2;

    tempera = ( ( m_tFine * bmp280::comp::temp::MULTIPLIER + bmp280::comp::temp::OFFSET ) >>
                bmp280::comp::temp::SHIFT_FINAL ) /
              bmp280::comp::temp::DIVISOR;

    LOG_DBG( "adcT = %u", adcT );
    LOG_DBG( "t_fine = %d", m_tFine );
    LOG_DBG( "Temperature is: %f", (double)tempera );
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
    m_digT1 = ( buf[1] << 8 ) | buf[0];
    m_digT2 = ( buf[3] << 8 ) | buf[2];
    m_digT3 = ( buf[5] << 8 ) | buf[4];
    m_digP1 = ( buf[7] << 8 ) | buf[6];
    m_digP2 = ( buf[9] << 8 ) | buf[8];
    m_digP3 = ( buf[11] << 8 ) | buf[10];
    m_digP4 = ( buf[13] << 8 ) | buf[12];
    m_digP5 = ( buf[15] << 8 ) | buf[14];
    m_digP6 = ( buf[17] << 8 ) | buf[16];
    m_digP7 = ( buf[19] << 8 ) | buf[18];
    m_digP8 = ( buf[21] << 8 ) | buf[20];
    m_digP9 = ( buf[23] << 8 ) | buf[22];

    LOG_DBG( "m_digT1= 0x%x", m_digT1 );
    LOG_DBG( "m_digT2= 0x%x", m_digT2 );
    LOG_DBG( "m_digT3= 0x%x", m_digT3 );
    LOG_DBG( "m_digP1= 0x%x", m_digP1 );
    LOG_DBG( "m_digP2= 0x%x", m_digP2 );
    LOG_DBG( "m_digP3= 0x%x", m_digP3 );
    LOG_DBG( "m_digP4= 0x%x", m_digP4 );
    LOG_DBG( "m_digP5= 0x%x", m_digP5 );
    LOG_DBG( "m_digP6= 0x%x", m_digP6 );
    LOG_DBG( "m_digP7= 0x%x", m_digP7 );
    LOG_DBG( "m_digP8= 0x%x", m_digP8 );
    LOG_DBG( "m_digP9= 0x%x", m_digP9 );
    return 0;
}
int BMP280::configure()
{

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

float BMP280::seaLevelPressure( float pressure ) const
{
    return pressure * powf( 1.0f - ( m_altitude / 44330.0f ), -5.255f );
}

float BMP280::altitude() const
{
    return m_altitude;
}
void BMP280::altitude( float alt )
{
    m_altitude = alt;
}
