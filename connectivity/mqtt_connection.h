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

#include <zephyr/kernel.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/sys/atomic.h>

enum MqttConnectionError
{
    MQTT_CONNECTION_OK = 0,
    MQTT_CONNECTION_NOT_INITIALIZED = -1,
    MQTT_CONNECTION_NO_BROKER = -2,
    MQTT_CONNECTION_NOT_CONNECTED = -3,
    MQTT_CONNECTION_DNS_FAILED = -4,
    MQTT_CONNECTION_CONNECT_FAILED = -5,
    MQTT_CONNECTION_REJECTED = -6,
    MQTT_CONNECTION_TIMEOUT = -7,
    MQTT_CONNECTION_PUBLISH_FAILED = -8,
    MQTT_CONNECTION_INVALID_ARGUMENT = -9,
    MQTT_CONNECTION_TLS_SETUP_FAILED = -10,
};

/*
 * MQTT 3.1.1 client built on Zephyr's MQTT library. With
 * CONFIG_MQTT_LIB_TLS it connects over TLS and checks the broker's
 * certificate against CONFIG_MQTT_BROKER_CA_CERT_FILE and its host name;
 * otherwise it uses plain TCP. The broker, username and password come
 * from Kconfig (normally a git-ignored mqtt_credentials.conf). A
 * background thread waits for an
 * IPv4 address, resolves the broker, connects, answers keepalives and
 * reconnects every CONFIG_MQTT_RECONNECT_INTERVAL_SEC seconds after a
 * failure, so callers only ever call publish(). The session is dropped
 * within about a second of the network going down, and whenever the broker
 * leaves a QoS 1 message unacknowledged for too long, so isConnected()
 * doesn't stay true over a dead link. publish() is safe to call
 * from any thread. Only one instance may exist, because Zephyr's MQTT
 * event callback is a plain C function.
 */
class MqttConnection final : public IMqttClient
{
  public:
    MqttConnection();
    ~MqttConnection() override;

    int init( const char* clientId, const char* availabilityTopic ) override;
    int connect() override;
    int disconnect() override;
    bool isConnected() const override;
    int publish( const char* topic, const char* payload, size_t length, MqttQos qos, bool retain ) override;

  private:
    enum Flag
    {
        FLAG_INITIALIZED = 0,
        FLAG_WANTED,
        FLAG_CONNECTED,
        FLAG_CONNACK_RECEIVED,
    };

    void runWorker();
    bool networkReady() const;
    int setupTransport();
    int resolveBroker();
    int socketFd() const;
    int openSession();
    void serviceSession();
    void closeSession( bool graceful );
    int pollSocket( int timeoutMs );
    void trackPendingAck( uint16_t messageId );
    void clearPendingAck( uint16_t messageId );
    bool pendingAckOverdue();
    void onMqttEvent( const struct mqtt_evt& evt );

    static void workerEntry( void* self, void* unused1, void* unused2 );
    static void mqttEventHandler( struct mqtt_client* client, const struct mqtt_evt* evt );

    static MqttConnection* s_instance;

    struct mqtt_client m_client;
    struct net_sockaddr_storage m_broker;
    struct mqtt_utf8 m_username;
    struct mqtt_utf8 m_password;
    struct mqtt_topic m_willTopic;
    struct mqtt_utf8 m_willMessage;
    const char* m_availabilityTopic;
    uint8_t m_rxBuffer[128];
    uint8_t m_txBuffer[512];
    struct k_thread m_thread;
    struct k_sem m_wakeSem;
    atomic_t m_flags;
    atomic_t m_messageId;
    // Oldest QoS 1 message still waiting for the broker's PUBACK (0 = none)
    // and when it was sent, guarded by m_ackLock.
    struct k_spinlock m_ackLock;
    uint16_t m_pendingAckId;
    int64_t m_pendingAckSinceMs;
};
