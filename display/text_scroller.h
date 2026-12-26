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

#pragma once

#include "../interfaces/imatrix_display.h"

#include <cstddef>
#include <cstdint>
#include <zephyr/kernel.h>

enum TextScrollerError
{
    TEXT_SCROLLER_OK = 0,
    TEXT_SCROLLER_ALREADY_STARTED = -1,
};

// Shows text on an LED matrix from its own thread, so scrolling stays
// smooth whatever the rest of the app is doing. Each round holds a short
// headline still in the middle of the display, if it fits, then scrolls the
// ticker across it from right to left.
class TextScroller final
{
  public:
    explicit TextScroller( IMatrixDisplay& display );
    ~TextScroller();

    // The display must be initialized before this is called.
    int start();
    // Copies both strings; they are shown from the next round on, so text
    // never jumps in the middle of a scroll. Either may be empty, and longer
    // text is cut short.
    void setText( const char* headline, const char* ticker );

  private:
    static constexpr size_t kHeadlineSize = 24;
    static constexpr size_t kTickerSize = 128;
    static constexpr size_t kStripMaxColumns = 640;

    void runWorker();
    void showHeadline();
    void scrollTicker();
    uint16_t render( const char* text );
    void drawWindow( int32_t offset, uint16_t stripColumns );

    static void workerEntry( void* self, void* unused1, void* unused2 );

    IMatrixDisplay& m_display;
    struct k_thread m_thread;
    bool m_started;
    // Text handed over by setText(), guarded by m_textLock.
    struct k_mutex m_textLock;
    char m_nextHeadline[kHeadlineSize];
    char m_nextTicker[kTickerSize];
    // Text of the current round, used only by the worker thread.
    char m_headline[kHeadlineSize];
    char m_ticker[kTickerSize];
    uint8_t m_strip[kStripMaxColumns];
    matrix_frame_t m_frame;
};
