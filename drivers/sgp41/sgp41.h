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

#include <array>
#include <cstdint>

class Sgp41 final
{
  public:
    Sgp41( const struct device* i2c_device );
    ~Sgp41() = default;
    bool serialNumber( std::array<uint16_t, 3>& serialNumberData );
    int init();
    bool measure( uint16_t& voc, uint16_t& nox, float temp = 0, float hum = 0 );

  private:
    int startOfConversion();
    const struct device* i2c_dev = nullptr;
    uint8_t crc( uint16_t inputData, uint8_t len );
    // bool serialNumber( std::array<uint16_t, 3>& serialNumberData );
    uint16_t toUint16( uint8_t msb, uint8_t lsb );
    bool executeConditioning();
    uint16_t tempToTicks( float temp );
    uint16_t humidityToTicks( float hum );
};