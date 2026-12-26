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

#include <cstdint>

// Proportional font for 8-row LED matrices: capitals and digits are 7 rows
// tall, and g, j, p, q, y and a few symbols use the 8th row.
constexpr uint8_t kMatrixGlyphMaxWidth = 7;

struct matrix_glyph_t
{
    uint8_t width;                          // columns used, 1 to kMatrixGlyphMaxWidth
    uint8_t columns[kMatrixGlyphMaxWidth];  // left to right, bit 0 = top row
};

// Pictures outside ASCII, written into text as these character codes.
constexpr char kGlyphThermometer = '\x01';
constexpr char kGlyphDroplet = '\x02';
constexpr char kGlyphPressureGauge = '\x03';
constexpr char kGlyphLeaf = '\x04';
constexpr char kGlyphDegree = '\x05';

// Glyph for c: printable ASCII or one of the pictures above. Any other
// character comes back as '?'.
const matrix_glyph_t& matrixGlyph( char c );
