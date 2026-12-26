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

#include "../interfaces/imqtt_client.h"
#include "../models/env_data.h"

#include <cstddef>
#include <cstdint>

enum TelemetryPublisherError
{
    TELEMETRY_PUBLISHER_OK = 0,
    TELEMETRY_PUBLISHER_NO_DEVICE_ID = -1,
    TELEMETRY_PUBLISHER_TOPIC_TOO_LONG = -2,
    TELEMETRY_PUBLISHER_PAYLOAD_TOO_LONG = -3,
    TELEMETRY_PUBLISHER_PUBLISH_FAILED = -4,
};

/*
 * Turns env_data_t readings into JSON and publishes them through an
 * IMqttClient on this device's own topics:
 *
 *   <CONFIG_MQTT_TOPIC_ROOT>/<device id>/telemetry     readings, JSON
 *   <CONFIG_MQTT_TOPIC_ROOT>/<device id>/availability  "online" / "offline"
 *
 * The device id is CONFIG_MQTT_DEVICE_ID if set, otherwise the network
 * interface's MAC address as 12 lowercase hex digits, so every board gets
 * its own topics with no per-device setup.
 */
class TelemetryPublisher final
{
  public:
    explicit TelemetryPublisher( IMqttClient& mqtt );

    // Reads the device id and builds the client id and topics from it.
    // Call once, before init() of the IMqttClient that uses them.
    int initTopics();
    int publish( const env_data_t& data, int32_t rssiDbm );

    const char* deviceId() const;
    const char* clientId() const;
    const char* availabilityTopic() const;
    const char* telemetryTopic() const;

  private:
    int readDeviceId();
    int buildTopics();

    IMqttClient& m_mqtt;
    char m_deviceId[33];
    char m_clientId[48];
    char m_availabilityTopic[96];
    char m_telemetryTopic[96];
    char m_payload[384];
};
