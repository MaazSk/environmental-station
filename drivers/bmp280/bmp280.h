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

#include <stdint.h>

class BMP280 final
{
  public:
    BMP280( const struct device* i2c_device, float altitude = CONFIG_BMP280_ALTITUDE );
    ~BMP280() = default;
    int init();
    int pressure( float& pres );
    int temperature( float& temperature );
    float altitude() const;
    void altitude(float alt);
    float seaLevelPressure(float pressure) const;

  private:
    const struct device* i2c_dev = nullptr;
    int calibration();
    int configure();
    int id();
    int reset();
    void pressureOverSampling( uint8_t overSampling );
    uint8_t pressureOverSampling();
    int read( uint8_t* buf, uint32_t numBytes, uint16_t addr );
    int write( const uint8_t* buf, uint32_t numBytes, uint16_t addr );
    int ctrlMeas();
    uint16_t m_digT1;
    int16_t m_digT2;
    int16_t m_digT3;
    uint16_t m_digP1;
    int16_t m_digP2;
    int16_t m_digP3;
    int16_t m_digP4;
    int16_t m_digP5;
    int16_t m_digP6;
    int16_t m_digP7;
    int16_t m_digP8;
    int16_t m_digP9;
    int32_t m_tFine;

    float m_altitude;
};
