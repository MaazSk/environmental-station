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

#include <cstddef>
#include <cstdint>

enum class MqttQos : uint8_t
{
    AT_MOST_ONCE = 0,
    AT_LEAST_ONCE = 1,
};

class IMqttClient
{
  public:
    virtual ~IMqttClient() = default;

    // clientId must be unique per broker. availabilityTopic receives a
    // retained "online" after every connect, and the broker publishes a
    // retained "offline" there (last will) if the device drops off.
    // Both strings must stay valid for the client's lifetime.
    virtual int init( const char* clientId, const char* availabilityTopic ) = 0;

    // Starts the session and returns at once; the client connects, and
    // reconnects after any drop, in the background until disconnect().
    virtual int connect() = 0;
    virtual int disconnect() = 0;
    virtual bool isConnected() const = 0;
    virtual int publish( const char* topic, const char* payload, size_t length, MqttQos qos, bool retain ) = 0;
};
