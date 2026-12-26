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

#include "text_scroller.h"
#include "matrix_font.h"

#include <string.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>

LOG_MODULE_REGISTER( text_scroller, CONFIG_WEATHER_STATION_LOG_LEVEL );

// Blank columns between two characters.
static constexpr uint16_t kLetterSpacing = 1;
// How often to look again when there is no text to show yet.
static constexpr int32_t kIdlePollMs = 100;
static constexpr int32_t kScrollStepMs = CONFIG_LED_MATRIX_SCROLL_STEP_MS;
static constexpr int32_t kHeadlineHoldMs = CONFIG_LED_MATRIX_HEADLINE_HOLD_MS;

// Lower priority than the MQTT thread; it only sleeps and draws.
static constexpr int kWorkerPriority = K_PRIO_PREEMPT( 8 );

K_THREAD_STACK_DEFINE( s_ledMatrixStack, CONFIG_LED_MATRIX_THREAD_STACK_SIZE );

TextScroller::TextScroller( IMatrixDisplay& display )
        : m_display( display ),
          m_thread{},
          m_started( false ),
          m_textLock{},
          m_nextHeadline{},
          m_nextTicker{},
          m_headline{},
          m_ticker{},
          m_strip{},
          m_frame{}
{
    k_mutex_init( &m_textLock );
}

TextScroller::~TextScroller()
{
    if( m_started )
    {
        k_thread_abort( &m_thread );
    }
}

int TextScroller::start()
{
    if( m_started )
    {
        return TEXT_SCROLLER_ALREADY_STARTED;
    }
    k_thread_create( &m_thread, s_ledMatrixStack, K_THREAD_STACK_SIZEOF( s_ledMatrixStack ), workerEntry, this,
                     nullptr, nullptr, kWorkerPriority, 0, K_NO_WAIT );
    k_thread_name_set( &m_thread, "led_matrix" );
    m_started = true;
    return TEXT_SCROLLER_OK;
}

void TextScroller::setText( const char* headline, const char* ticker )
{
    k_mutex_lock( &m_textLock, K_FOREVER );
    snprintk( m_nextHeadline, sizeof( m_nextHeadline ), "%s", ( headline != nullptr ) ? headline : "" );
    snprintk( m_nextTicker, sizeof( m_nextTicker ), "%s", ( ticker != nullptr ) ? ticker : "" );
    k_mutex_unlock( &m_textLock );
}

void TextScroller::workerEntry( void* self, void* unused1, void* unused2 )
{
    ARG_UNUSED( unused1 );
    ARG_UNUSED( unused2 );
    static_cast<TextScroller*>( self )->runWorker();
}

void TextScroller::runWorker()
{
    while( true )
    {
        // Take the latest text once per round, so a scroll always finishes
        // with the text it started with.
        k_mutex_lock( &m_textLock, K_FOREVER );
        memcpy( m_headline, m_nextHeadline, sizeof( m_headline ) );
        memcpy( m_ticker, m_nextTicker, sizeof( m_ticker ) );
        k_mutex_unlock( &m_textLock );

        if( m_headline[0] == '\0' && m_ticker[0] == '\0' )
        {
            k_msleep( kIdlePollMs );
            continue;
        }
        showHeadline();
        scrollTicker();
    }
}

void TextScroller::showHeadline()
{
    if( m_headline[0] == '\0' )
    {
        return;
    }
    const uint16_t columns = render( m_headline );
    const uint16_t displayColumns = m_display.width();
    if( columns > displayColumns )
    {
        // Too wide to hold still; the ticker carries the same reading.
        LOG_DBG( "Headline \"%s\" is wider than the display, skipping it", m_headline );
        return;
    }
    // A negative offset puts blank columns before the text, centring it.
    drawWindow( -static_cast<int32_t>( ( displayColumns - columns ) / 2U ), columns );
    k_msleep( kHeadlineHoldMs );
}

void TextScroller::scrollTicker()
{
    if( m_ticker[0] == '\0' )
    {
        return;
    }
    const uint16_t columns = render( m_ticker );
    // Enter from the right edge and scroll until the last column has left
    // on the left, one column per step.
    for( int32_t offset = -static_cast<int32_t>( m_display.width() ); offset <= static_cast<int32_t>( columns );
         offset++ )
    {
        drawWindow( offset, columns );
        k_msleep( kScrollStepMs );
    }
}

uint16_t TextScroller::render( const char* text )
{
    uint16_t columns = 0;
    for( const char* c = text; *c != '\0'; ++c )
    {
        const matrix_glyph_t& glyph = matrixGlyph( *c );
        const uint16_t spacing = ( columns > 0 ) ? kLetterSpacing : 0U;
        if( static_cast<size_t>( columns + spacing + glyph.width ) > kStripMaxColumns )
        {
            LOG_WRN( "Text is too long for the LED matrix, cutting it short" );
            break;
        }
        memset( &m_strip[columns], 0, spacing );
        columns += spacing;
        memcpy( &m_strip[columns], glyph.columns, glyph.width );
        columns += glyph.width;
    }
    return columns;
}

void TextScroller::drawWindow( int32_t offset, uint16_t stripColumns )
{
    const uint16_t displayColumns = m_display.width();
    for( uint16_t x = 0; x < displayColumns; x++ )
    {
        const int32_t column = offset + x;
        m_frame.columns[x] = ( column >= 0 && column < static_cast<int32_t>( stripColumns ) ) ? m_strip[column] : 0U;
    }
    // A failed write is logged by the display; the next frame tries again.
    m_display.show( m_frame );
}
