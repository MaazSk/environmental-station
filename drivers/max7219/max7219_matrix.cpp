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

#include "max7219_matrix.h"

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER( max7219_matrix, CONFIG_WEATHER_STATION_LOG_LEVEL );

// MAX7219 registers (datasheet table 2). Registers 1 to 8 hold the LEDs of
// rows 0 to 7.
constexpr uint8_t MAX7219_REG_ROW0 = 0x01;
constexpr uint8_t MAX7219_REG_DECODE_MODE = 0x09;
constexpr uint8_t MAX7219_REG_INTENSITY = 0x0A;
constexpr uint8_t MAX7219_REG_SCAN_LIMIT = 0x0B;
constexpr uint8_t MAX7219_REG_SHUTDOWN = 0x0C;
constexpr uint8_t MAX7219_REG_DISPLAY_TEST = 0x0F;

constexpr uint8_t MAX7219_NO_DECODE = 0x00;     // each bit drives one LED
constexpr uint8_t MAX7219_SCAN_ALL_ROWS = 0x07; // scan rows 0 to 7
constexpr uint8_t MAX7219_NORMAL_OPERATION = 0x01;
constexpr uint8_t MAX7219_DISPLAY_TEST_OFF = 0x00;
constexpr uint8_t MAX7219_DISPLAY_TEST_ON = 0x01; // every LED on, whatever else is set
constexpr uint8_t MAX7219_INTENSITY_MAX = 0x0F;

constexpr uint16_t MAX7219_SIZE = 8; // each MAX7219 drives 8x8 LEDs

// How often the setup registers are sent again; see the class comment.
static constexpr int64_t kSetupRefreshMs = 2 * MSEC_PER_SEC;

Max7219Matrix::Max7219Matrix( const struct spi_dt_spec& spi, uint8_t modules, uint8_t intensity )
        : m_spi( spi ),
          m_modules( modules ),
          m_intensity( intensity ),
          m_nextSetupMs( 0 ),
          m_writeFailing( false ),
          m_tx{}
{
}

int Max7219Matrix::init()
{
    if( m_modules == 0 || m_modules > kMaxModules )
    {
        LOG_ERR( "Unsupported number of MAX7219 modules: %u", m_modules );
        return MAX7219_MATRIX_UNSUPPORTED_LAYOUT;
    }
    if( !spi_is_ready_dt( &m_spi ) )
    {
        LOG_ERR( "MAX7219 SPI bus not ready" );
        return MAX7219_MATRIX_NOT_READY;
    }

#if ( CONFIG_LED_MATRIX_LAMP_TEST_MS > 0 )
    // Light every LED for a moment, like a lamp test. Display test mode
    // overrides shutdown and every other setting, so if the LEDs stay dark
    // now, the signals or power aren't reaching the display.
    int ret = writeAll( MAX7219_REG_DISPLAY_TEST, MAX7219_DISPLAY_TEST_ON );
    if( ret != 0 )
    {
        logWriteResult( ret );
        return MAX7219_MATRIX_WRITE_FAILED;
    }
    LOG_INF( "MAX7219 lamp test: all LEDs should be on for %d ms", CONFIG_LED_MATRIX_LAMP_TEST_MS );
    k_msleep( CONFIG_LED_MATRIX_LAMP_TEST_MS );
#else
    int ret = 0;
#endif

    // Start from a dark display rather than whatever the LEDs last showed.
    // show() sends the setup first, which also ends the lamp test.
    const matrix_frame_t blank{};
    ret = show( blank );
    if( ret != MAX7219_MATRIX_OK )
    {
        return ret;
    }
    LOG_INF( "MAX7219 matrix set up: %u modules, %u columns, intensity %u", m_modules, width(), m_intensity );
    return MAX7219_MATRIX_OK;
}

uint16_t Max7219Matrix::width() const
{
    return m_modules * MAX7219_SIZE;
}

int Max7219Matrix::show( const matrix_frame_t& frame )
{
    const int64_t now = k_uptime_get();
    if( now >= m_nextSetupMs )
    {
        int ret = setup();
        logWriteResult( ret );
        if( ret != 0 )
        {
            return MAX7219_MATRIX_WRITE_FAILED;
        }
        m_nextSetupMs = now + kSetupRefreshMs;
    }

#if defined( CONFIG_LED_MATRIX_ROTATE_180 )
    const uint16_t columns = width();
#endif
    for( uint16_t y = 0; y < MAX7219_SIZE; y++ )
    {
        // On these modules the chip next to DIN drives the rightmost block,
        // so the first pair sent (furthest chip) is the leftmost block.
        // Bit 7 of a row is the block's leftmost LED and bit 0 its
        // rightmost, as seen on the 4-in-1 module itself.
        for( uint16_t block = 0; block < m_modules; block++ )
        {
            uint8_t row = 0;
            for( uint16_t c = 0; c < MAX7219_SIZE; c++ )
            {
                const uint16_t x = ( block * MAX7219_SIZE ) + c;
#if defined( CONFIG_LED_MATRIX_ROTATE_180 )
                // Mounted upside down: the strip's last column shows first,
                // bottom row on top.
                const uint8_t column = frame.columns[columns - 1U - x];
                const uint8_t mask = static_cast<uint8_t>( 1U << ( MAX7219_SIZE - 1U - y ) );
#else
                const uint8_t column = frame.columns[x];
                const uint8_t mask = static_cast<uint8_t>( 1U << y );
#endif
                if( ( column & mask ) != 0U )
                {
                    row |= static_cast<uint8_t>( 1U << ( MAX7219_SIZE - 1U - c ) );
                }
            }
            m_tx[block * 2U] = static_cast<uint8_t>( MAX7219_REG_ROW0 + y );
            m_tx[( block * 2U ) + 1U] = row;
        }

        int ret = transmit();
        logWriteResult( ret );
        if( ret != 0 )
        {
            // Send the setup again with the next frame, in case the chips
            // missed part of it.
            m_nextSetupMs = 0;
            return MAX7219_MATRIX_WRITE_FAILED;
        }
    }
    return MAX7219_MATRIX_OK;
}

int Max7219Matrix::setup()
{
    const uint8_t intensity = ( m_intensity > MAX7219_INTENSITY_MAX ) ? MAX7219_INTENSITY_MAX : m_intensity;
    // Display test lights every LED and overrides everything else, so it
    // goes off first; leaving shutdown comes last, once the rest is set.
    int ret = writeAll( MAX7219_REG_DISPLAY_TEST, MAX7219_DISPLAY_TEST_OFF );
    if( ret == 0 )
    {
        ret = writeAll( MAX7219_REG_DECODE_MODE, MAX7219_NO_DECODE );
    }
    if( ret == 0 )
    {
        ret = writeAll( MAX7219_REG_SCAN_LIMIT, MAX7219_SCAN_ALL_ROWS );
    }
    if( ret == 0 )
    {
        ret = writeAll( MAX7219_REG_INTENSITY, intensity );
    }
    if( ret == 0 )
    {
        ret = writeAll( MAX7219_REG_SHUTDOWN, MAX7219_NORMAL_OPERATION );
    }
    return ret;
}

int Max7219Matrix::writeAll( uint8_t reg, uint8_t value )
{
    for( uint16_t i = 0; i < m_modules; i++ )
    {
        m_tx[i * 2U] = reg;
        m_tx[( i * 2U ) + 1U] = value;
    }
    return transmit();
}

int Max7219Matrix::transmit()
{
    // All chips latch their pair when CS goes high at the end.
    const struct spi_buf buf = { .buf = m_tx, .len = static_cast<size_t>( m_modules ) * 2U };
    const struct spi_buf_set bufs = { .buffers = &buf, .count = 1U };
    return spi_write_dt( &m_spi, &bufs );
}

void Max7219Matrix::logWriteResult( int ret )
{
    // Frames come many times a second, so only log when writes start or
    // stop failing.
    if( ret != 0 && !m_writeFailing )
    {
        LOG_ERR( "MAX7219 SPI write failed err: %d", ret );
        m_writeFailing = true;
    }
    else if( ret == 0 && m_writeFailing )
    {
        LOG_INF( "MAX7219 SPI writes are working again" );
        m_writeFailing = false;
    }
}
