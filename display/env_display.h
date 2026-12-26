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

#include "../models/env_data.h"
#include "text_scroller.h"

#include <cstddef>

// Turns readings into text for the LED matrix: the temperature held still,
// then a ticker with temperature, humidity, sea level pressure and air
// quality, each behind a small picture.
class EnvDisplay final
{
  public:
    explicit EnvDisplay( TextScroller& scroller );

    // Shown until the first reading arrives.
    void showWelcome();
    // A sensor that failed this time is left out rather than shown stale.
    void show( const env_data_t& data );

  private:
    static constexpr size_t kHeadlineSize = 24;
    static constexpr size_t kTickerSize = 128;

    void appendTicker( size_t& length, const char* text );

    TextScroller& m_scroller;
    char m_headline[kHeadlineSize];
    char m_ticker[kTickerSize];
};
