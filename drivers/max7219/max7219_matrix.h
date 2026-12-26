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

#include <zephyr/drivers/spi.h>

enum Max7219MatrixError
{
    MAX7219_MATRIX_OK = 0,
    MAX7219_MATRIX_NOT_READY = -1,
    MAX7219_MATRIX_UNSUPPORTED_LAYOUT = -2,
    MAX7219_MATRIX_WRITE_FAILED = -3,
};

// A strip of MAX7219 8x8 modules chained side by side on one SPI chip
// select, such as the common 4-in-1 32x8 module.
//
// Each MAX7219 starts up dark (in shutdown) and forgets its setup whenever
// it loses power, so the setup is sent again every few seconds. That way a
// display powered from its own supply lights up even if it comes on after
// the board, or after a glitch on the wires.
class Max7219Matrix final : public IMatrixDisplay
{
  public:
    // modules: number of chained MAX7219s; intensity: brightness 0 to 15.
    Max7219Matrix( const struct spi_dt_spec& spi, uint8_t modules, uint8_t intensity );
    ~Max7219Matrix() override = default;

    int init() override;
    uint16_t width() const override;
    int show( const matrix_frame_t& frame ) override;

  private:
    static constexpr uint8_t kMaxModules = kMatrixFrameMaxColumns / 8;

    int setup();
    int writeAll( uint8_t reg, uint8_t value );
    int transmit();
    void logWriteResult( int ret );

    const struct spi_dt_spec m_spi;
    const uint8_t m_modules;
    const uint8_t m_intensity;
    int64_t m_nextSetupMs;
    bool m_writeFailing;
    // One register write (address, value) per chip. The first pair sent
    // ends up in the chip furthest from DIN.
    uint8_t m_tx[kMaxModules * 2];
};
