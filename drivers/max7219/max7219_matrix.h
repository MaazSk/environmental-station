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

#include "../../interfaces/imatrix_display.h"

#include <zephyr/device.h>

enum Max7219MatrixError
{
    MAX7219_MATRIX_OK = 0,
    MAX7219_MATRIX_NOT_READY = -1,
    MAX7219_MATRIX_UNSUPPORTED_LAYOUT = -2,
    MAX7219_MATRIX_WRITE_FAILED = -3,
};

// A strip of MAX7219 8x8 modules chained side by side, such as the common
// 4-in-1 32x8 module. Drives Zephyr's "maxim,max7219" display driver, which
// sees the chain as one display 8 pixels wide and 8 x num-cascading pixels
// tall, and maps this strip's columns and rows onto it.
class Max7219Matrix final : public IMatrixDisplay
{
  public:
    explicit Max7219Matrix( const struct device* display );
    ~Max7219Matrix() override = default;

    int init() override;
    uint16_t width() const override;
    int show( const matrix_frame_t& frame ) override;

  private:
    const struct device* m_display;
    uint16_t m_modules;
    bool m_writeFailing;
    // One byte per module row in the Zephyr driver's layout: module m's row
    // r is byte m * 8 + r, and bit c of that byte is the module's column c.
    uint8_t m_rows[kMatrixFrameMaxColumns];
};
