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

#include <string.h>
#include <zephyr/drivers/display.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER( max7219_matrix, CONFIG_WEATHER_STATION_LOG_LEVEL );

static constexpr uint16_t kModuleSize = 8; // each MAX7219 drives 8x8 LEDs

Max7219Matrix::Max7219Matrix( const struct device* display )
        : m_display( display ),
          m_modules( 0 ),
          m_writeFailing( false ),
          m_rows{}
{
}

int Max7219Matrix::init()
{
    if( m_display == nullptr || !device_is_ready( m_display ) )
    {
        LOG_ERR( "MAX7219 display not ready" );
        return MAX7219_MATRIX_NOT_READY;
    }

    struct display_capabilities caps{};
    display_get_capabilities( m_display, &caps );
    const uint16_t modules = caps.y_resolution / kModuleSize;
    if( caps.x_resolution != kModuleSize || ( caps.y_resolution % kModuleSize ) != 0 || modules == 0 ||
        ( modules * kModuleSize ) > kMatrixFrameMaxColumns )
    {
        LOG_ERR( "Unsupported MAX7219 layout %ux%u", caps.x_resolution, caps.y_resolution );
        return MAX7219_MATRIX_UNSUPPORTED_LAYOUT;
    }
    m_modules = modules;

    // Start from a dark display rather than whatever the LEDs last showed.
    const matrix_frame_t blank{};
    int ret = show( blank );
    if( ret != MAX7219_MATRIX_OK )
    {
        return ret;
    }
    LOG_DBG( "MAX7219 matrix ready, %u modules, %u columns", m_modules, width() );
    return MAX7219_MATRIX_OK;
}

uint16_t Max7219Matrix::width() const
{
    return m_modules * kModuleSize;
}

int Max7219Matrix::show( const matrix_frame_t& frame )
{
    if( m_modules == 0 )
    {
        return MAX7219_MATRIX_NOT_READY;
    }

    const uint16_t columns = width();
    memset( m_rows, 0, sizeof( m_rows ) );
    for( uint16_t x = 0; x < columns; x++ )
    {
#if defined( CONFIG_LED_MATRIX_ROTATE_180 )
        // Mounted upside down: the strip's last column shows first, bottom row on top.
        const uint8_t column = frame.columns[columns - 1U - x];
#else
        const uint8_t column = frame.columns[x];
#endif
        // On these modules the first chip in the chain, the one next to DIN,
        // is the rightmost block, and bit 0 of a row is its leftmost LED.
        const uint16_t module = m_modules - 1U - ( x / kModuleSize );
        const uint8_t bit = static_cast<uint8_t>( 1U << ( x % kModuleSize ) );
        for( uint16_t y = 0; y < kModuleSize; y++ )
        {
#if defined( CONFIG_LED_MATRIX_ROTATE_180 )
            const bool lit = ( column & ( 1U << ( kModuleSize - 1U - y ) ) ) != 0U;
#else
            const bool lit = ( column & ( 1U << y ) ) != 0U;
#endif
            if( lit )
            {
                m_rows[( module * kModuleSize ) + y] |= bit;
            }
        }
    }

    // The whole chain goes out in one write: 8 pixels (one byte) per row,
    // one row per module row.
    struct display_buffer_descriptor desc{};
    desc.buf_size = m_modules * kModuleSize;
    desc.width = kModuleSize;
    desc.height = m_modules * kModuleSize;
    desc.pitch = kModuleSize;
    int ret = display_write( m_display, 0, 0, &desc, m_rows );
    // Frames come many times a second, so only log when writes start or
    // stop failing.
    if( ret != 0 )
    {
        if( !m_writeFailing )
        {
            LOG_ERR( "MAX7219 write failed err: %d", ret );
            m_writeFailing = true;
        }
        return MAX7219_MATRIX_WRITE_FAILED;
    }
    if( m_writeFailing )
    {
        LOG_INF( "MAX7219 writes are working again" );
        m_writeFailing = false;
    }
    return MAX7219_MATRIX_OK;
}
