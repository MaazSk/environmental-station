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

#include "env_display.h"
#include "matrix_font.h"

#include <cmath>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>

LOG_MODULE_REGISTER( env_display, CONFIG_WEATHER_STATION_LOG_LEVEL );

static constexpr char kWelcome[] = "ENVIRONMENTAL STATION";
static constexpr char kNoData[] = "NO SENSOR DATA";
// Blank space between two readings in the ticker.
static constexpr char kSeparator[] = "   ";

// Rough bands for the SGP41's VOC index, where 100 is the room's usual air
// and higher means more VOCs than usual.
static constexpr int32_t kVocGoodMax = 150;
static constexpr int32_t kVocFairMax = 250;
static constexpr int32_t kVocPoorMax = 400;

static const char* airQualityLabel( int32_t vocIndex )
{
    if( vocIndex <= kVocGoodMax )
    {
        return "GOOD";
    }
    if( vocIndex <= kVocFairMax )
    {
        return "FAIR";
    }
    if( vocIndex <= kVocPoorMax )
    {
        return "POOR";
    }
    return "BAD";
}

// Writes value with one decimal, such as -3.5, using integer formatting so
// the text doesn't depend on floating point printf support.
static void formatFixed1( float value, char* out, size_t size )
{
    const int32_t tenths = static_cast<int32_t>( std::lround( static_cast<double>( value ) * 10.0 ) );
    const uint32_t magnitude = static_cast<uint32_t>( tenths < 0 ? -tenths : tenths );
    snprintk( out, size, "%s%u.%u", tenths < 0 ? "-" : "", static_cast<unsigned int>( magnitude / 10U ),
              static_cast<unsigned int>( magnitude % 10U ) );
}

EnvDisplay::EnvDisplay( TextScroller& scroller )
        : m_scroller( scroller ),
          m_headline{},
          m_ticker{}
{
}

void EnvDisplay::showWelcome()
{
    m_scroller.setText( "", kWelcome );
}

void EnvDisplay::show( const env_data_t& data )
{
    char text[48];
    size_t length = 0;
    m_headline[0] = '\0';
    m_ticker[0] = '\0';

    if( data.temperatureHumidityValid && std::isfinite( data.temperature ) && std::isfinite( data.humidity ) )
    {
        char temperature[16];
        formatFixed1( data.temperature, temperature, sizeof( temperature ) );
        snprintk( m_headline, sizeof( m_headline ), "%s%cC", temperature, kGlyphDegree );

        snprintk( text, sizeof( text ), "%c %s%cC", kGlyphThermometer, temperature, kGlyphDegree );
        appendTicker( length, text );
        snprintk( text, sizeof( text ), "%c %d%% RH", kGlyphDroplet,
                  static_cast<int>( std::lround( static_cast<double>( data.humidity ) ) ) );
        appendTicker( length, text );
    }

    if( data.pressureValid && std::isfinite( data.seaLevelPressure ) )
    {
        // env_data_t holds pressures in pascals; 1 hPa = 100 Pa. Sea level
        // pressure is the figure weather reports use.
        snprintk( text, sizeof( text ), "%c %d hPa", kGlyphPressureGauge,
                  static_cast<int>( std::lround( static_cast<double>( data.seaLevelPressure ) / 100.0 ) ) );
        appendTicker( length, text );
    }

    if( data.gasValid )
    {
        // The gas index algorithm reports 0 while it learns the room's air,
        // for about the first minute after power up.
        if( data.vocIndex == 0 )
        {
            snprintk( text, sizeof( text ), "%c AIR WARMING UP", kGlyphLeaf );
        }
        else
        {
            snprintk( text, sizeof( text ), "%c AIR %s  VOC %d  NOx %d", kGlyphLeaf, airQualityLabel( data.vocIndex ),
                      static_cast<int>( data.vocIndex ), static_cast<int>( data.noxIndex ) );
        }
        appendTicker( length, text );
    }

    if( length == 0 )
    {
        appendTicker( length, kNoData );
    }
    m_scroller.setText( m_headline, m_ticker );
}

void EnvDisplay::appendTicker( size_t& length, const char* text )
{
    const int written = snprintk( &m_ticker[length], sizeof( m_ticker ) - length, "%s%s",
                                  ( length > 0 ) ? kSeparator : "", text );
    if( written < 0 || length + static_cast<size_t>( written ) >= sizeof( m_ticker ) )
    {
        LOG_WRN( "LED matrix ticker text is too long, leaving out \"%s\"", text );
        m_ticker[length] = '\0';
        return;
    }
    length += static_cast<size_t>( written );
}
