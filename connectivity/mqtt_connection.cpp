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

#include "mqtt_connection.h"

#include <errno.h>
#include <string.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/socket.h>

#if defined( CONFIG_MQTT_LIB_TLS )
#include <zephyr/net/tls_credentials.h>
#endif

LOG_MODULE_REGISTER( mqtt_connection, CONFIG_WEATHER_STATION_LOG_LEVEL );

// Broker settings come from Kconfig, normally a git-ignored
// mqtt_credentials.conf. sizeof() includes the terminating NUL.
static constexpr size_t kHostnameLength = sizeof( CONFIG_MQTT_BROKER_HOSTNAME ) - 1;
static constexpr size_t kUsernameLength = sizeof( CONFIG_MQTT_BROKER_USERNAME ) - 1;
static constexpr size_t kPasswordLength = sizeof( CONFIG_MQTT_BROKER_PASSWORD ) - 1;

static_assert( kPasswordLength == 0 || kUsernameLength > 0,
               "MQTT 3.1.1 only sends a password together with a username: set CONFIG_MQTT_BROKER_USERNAME too" );

static constexpr char kOnline[] = "online";
static constexpr char kOffline[] = "offline";

// How long to wait for the broker to accept the connection (CONNACK).
static constexpr int64_t kConnackTimeoutMs = 10 * MSEC_PER_SEC;
// Longest single wait on the socket, so disconnect() and a lost network are
// noticed quickly.
static constexpr int kPollSliceMs = MSEC_PER_SEC;
// How long the broker may take to acknowledge a QoS 1 message before the
// connection is treated as dead. Keepalive pings alone take up to two
// keepalive periods to notice that.
static constexpr int64_t kPubackTimeoutMs = 15 * MSEC_PER_SEC;

static constexpr int kWorkerPriority = K_PRIO_PREEMPT( 7 );

#if defined( CONFIG_MQTT_LIB_TLS )
// CA certificate(s) from CONFIG_MQTT_BROKER_CA_CERT_FILE, embedded at build
// time. Mbed TLS parses PEM only with a terminating NUL, counted in the size.
static const unsigned char kCaCertificate[] = {
#include "mqtt_ca_certificate.inc"
    0x00
};

// Tag under which the CA is registered with Zephyr's TLS credential store.
static const sec_tag_t kSecTags[] = { 0x4d515454 }; // "MQTT"
#endif

K_THREAD_STACK_DEFINE( s_mqttWorkerStack, CONFIG_MQTT_THREAD_STACK_SIZE );

MqttConnection* MqttConnection::s_instance = nullptr;

MqttConnection::MqttConnection()
        : m_client{},
          m_broker{},
          m_username{},
          m_password{},
          m_willTopic{},
          m_willMessage{},
          m_availabilityTopic( nullptr ),
          m_rxBuffer{},
          m_txBuffer{},
          m_thread{},
          m_wakeSem{},
          m_flags( ATOMIC_INIT( 0 ) ),
          m_messageId( ATOMIC_INIT( 0 ) ),
          m_ackLock{},
          m_pendingAckId( 0 ),
          m_pendingAckSinceMs( 0 )
{
    __ASSERT( s_instance == nullptr, "Only one MqttConnection may exist" );
    s_instance = this;
}

MqttConnection::~MqttConnection()
{
    if( atomic_test_bit( &m_flags, FLAG_INITIALIZED ) )
    {
        k_thread_abort( &m_thread );
        mqtt_abort( &m_client );
    }
    s_instance = nullptr;
}

int MqttConnection::init( const char* clientId, const char* availabilityTopic )
{
    if( clientId == nullptr || clientId[0] == '\0' || availabilityTopic == nullptr || availabilityTopic[0] == '\0' )
    {
        return MQTT_CONNECTION_INVALID_ARGUMENT;
    }
    if( atomic_test_bit( &m_flags, FLAG_INITIALIZED ) )
    {
        return MQTT_CONNECTION_OK;
    }

    m_availabilityTopic = availabilityTopic;

    // The client is set up once and reused for every reconnect.
    mqtt_client_init( &m_client );
    m_client.broker = &m_broker;
    m_client.evt_cb = mqttEventHandler;
    m_client.client_id.utf8 = reinterpret_cast<const uint8_t*>( clientId );
    m_client.client_id.size = strlen( clientId );
    m_client.protocol_version = MQTT_VERSION_3_1_1;
    // The station only publishes, so there is no session state worth keeping.
    m_client.clean_session = 1U;

    if( kUsernameLength > 0 )
    {
        m_username.utf8 = reinterpret_cast<const uint8_t*>( CONFIG_MQTT_BROKER_USERNAME );
        m_username.size = kUsernameLength;
        m_client.user_name = &m_username;
    }
    if( kPasswordLength > 0 )
    {
        m_password.utf8 = reinterpret_cast<const uint8_t*>( CONFIG_MQTT_BROKER_PASSWORD );
        m_password.size = kPasswordLength;
        m_client.password = &m_password;
    }

    // If the device vanishes without saying goodbye, the broker marks it
    // offline for everyone watching the availability topic.
    m_willTopic.topic.utf8 = reinterpret_cast<const uint8_t*>( m_availabilityTopic );
    m_willTopic.topic.size = strlen( m_availabilityTopic );
    m_willTopic.qos = MQTT_QOS_1_AT_LEAST_ONCE;
    m_willMessage.utf8 = reinterpret_cast<const uint8_t*>( kOffline );
    m_willMessage.size = sizeof( kOffline ) - 1;
    m_client.will_topic = &m_willTopic;
    m_client.will_message = &m_willMessage;
    m_client.will_retain = 1U;

    m_client.rx_buf = m_rxBuffer;
    m_client.rx_buf_size = sizeof( m_rxBuffer );
    m_client.tx_buf = m_txBuffer;
    m_client.tx_buf_size = sizeof( m_txBuffer );

    int ret = setupTransport();
    if( ret != MQTT_CONNECTION_OK )
    {
        return ret;
    }

    k_sem_init( &m_wakeSem, 0, 1 );
    k_thread_create( &m_thread, s_mqttWorkerStack, K_THREAD_STACK_SIZEOF( s_mqttWorkerStack ), workerEntry, this,
                     nullptr, nullptr, kWorkerPriority, 0, K_NO_WAIT );
    k_thread_name_set( &m_thread, "mqtt" );

    atomic_set_bit( &m_flags, FLAG_INITIALIZED );
    LOG_DBG( "MQTT client %s is ready to use", clientId );
    return MQTT_CONNECTION_OK;
}

int MqttConnection::connect()
{
    if( !atomic_test_bit( &m_flags, FLAG_INITIALIZED ) )
    {
        LOG_ERR( "MQTT is not initialized" );
        return MQTT_CONNECTION_NOT_INITIALIZED;
    }
    if( kHostnameLength == 0 )
    {
        LOG_WRN( "No MQTT broker set, see mqtt_credentials.conf.example" );
        return MQTT_CONNECTION_NO_BROKER;
    }

    atomic_set_bit( &m_flags, FLAG_WANTED );
    k_sem_give( &m_wakeSem );
    return MQTT_CONNECTION_OK;
}

int MqttConnection::disconnect()
{
    if( !atomic_test_bit( &m_flags, FLAG_INITIALIZED ) )
    {
        return MQTT_CONNECTION_NOT_INITIALIZED;
    }

    atomic_clear_bit( &m_flags, FLAG_WANTED );
    k_sem_give( &m_wakeSem );
    return MQTT_CONNECTION_OK;
}

bool MqttConnection::isConnected() const
{
    return atomic_test_bit( &m_flags, FLAG_CONNECTED );
}

int MqttConnection::publish( const char* topic, const char* payload, size_t length, MqttQos qos, bool retain )
{
    if( topic == nullptr || topic[0] == '\0' || ( payload == nullptr && length > 0 ) )
    {
        return MQTT_CONNECTION_INVALID_ARGUMENT;
    }
    if( !isConnected() )
    {
        return MQTT_CONNECTION_NOT_CONNECTED;
    }

    struct mqtt_publish_param param = {};
    param.message.topic.topic.utf8 = reinterpret_cast<const uint8_t*>( topic );
    param.message.topic.topic.size = strlen( topic );
    param.message.topic.qos = static_cast<uint8_t>( qos );
    param.message.payload.data = reinterpret_cast<uint8_t*>( const_cast<char*>( payload ) );
    param.message.payload.len = length;
    // Message ids are 1 to 65535; 0 is reserved.
    param.message_id = static_cast<uint16_t>( ( static_cast<uint32_t>( atomic_inc( &m_messageId ) ) % UINT16_MAX ) + 1U );
    param.dup_flag = 0U;
    param.retain_flag = retain ? 1U : 0U;

    // Start timing before sending, so a quick PUBACK can't arrive first.
    if( qos == MqttQos::AT_LEAST_ONCE )
    {
        trackPendingAck( param.message_id );
    }
    // Zephyr's MQTT library locks the client internally, so this is safe
    // while the worker thread is reading from the socket.
    int ret = mqtt_publish( &m_client, &param );
    if( ret != 0 )
    {
        if( qos == MqttQos::AT_LEAST_ONCE )
        {
            clearPendingAck( param.message_id );
        }
        LOG_WRN( "MQTT publish to %s failed err: %d", topic, ret );
        return MQTT_CONNECTION_PUBLISH_FAILED;
    }
    return MQTT_CONNECTION_OK;
}

void MqttConnection::runWorker()
{
    while( true )
    {
        if( !atomic_test_bit( &m_flags, FLAG_WANTED ) )
        {
            k_sem_take( &m_wakeSem, K_FOREVER );
            continue;
        }
        if( !networkReady() )
        {
            // Quietly wait for WiFi and DHCP; WiFi logs its own state.
            k_sem_take( &m_wakeSem, K_SECONDS( 1 ) );
            continue;
        }

        if( openSession() == MQTT_CONNECTION_OK )
        {
            serviceSession();
        }

        if( atomic_test_bit( &m_flags, FLAG_WANTED ) )
        {
            k_sem_take( &m_wakeSem, K_SECONDS( CONFIG_MQTT_RECONNECT_INTERVAL_SEC ) );
        }
    }
}

int MqttConnection::setupTransport()
{
#if defined( CONFIG_MQTT_LIB_TLS )
    int ret = tls_credential_add( kSecTags[0], TLS_CREDENTIAL_CA_CERTIFICATE, kCaCertificate, sizeof( kCaCertificate ) );
    if( ret != 0 && ret != -EEXIST )
    {
        LOG_ERR( "Unable to load the MQTT broker CA certificate err: %d", ret );
        return MQTT_CONNECTION_TLS_SETUP_FAILED;
    }

    m_client.transport.type = MQTT_TRANSPORT_SECURE;
    struct mqtt_sec_config& tls = m_client.transport.tls.config;
    // Refuse any broker whose certificate isn't signed by our CA or doesn't
    // match CONFIG_MQTT_BROKER_HOSTNAME, so the password only ever goes to
    // the real broker. The host name is also sent as SNI.
    tls.peer_verify = ZSOCK_TLS_PEER_VERIFY_REQUIRED;
    tls.cipher_list = nullptr;
    tls.cipher_count = 0;
    tls.sec_tag_list = kSecTags;
    tls.sec_tag_count = ARRAY_SIZE( kSecTags );
    tls.hostname = CONFIG_MQTT_BROKER_HOSTNAME;
#else
    m_client.transport.type = MQTT_TRANSPORT_NON_SECURE;
#endif
    return MQTT_CONNECTION_OK;
}

int MqttConnection::socketFd() const
{
#if defined( CONFIG_MQTT_LIB_TLS )
    return m_client.transport.tls.sock;
#else
    return m_client.transport.tcp.sock;
#endif
}

bool MqttConnection::networkReady() const
{
    struct net_if* iface = net_if_get_default();
    return iface != nullptr && net_if_is_up( iface ) &&
           net_if_ipv4_get_global_addr( iface, NET_ADDR_PREFERRED ) != nullptr;
}

int MqttConnection::resolveBroker()
{
    // Resolved again before every connection, in case the broker's
    // address has changed.
    struct zsock_addrinfo hints = {};
    hints.ai_family = NET_AF_INET;
    hints.ai_socktype = NET_SOCK_STREAM;

    struct zsock_addrinfo* result = nullptr;
    int ret = zsock_getaddrinfo( CONFIG_MQTT_BROKER_HOSTNAME, nullptr, &hints, &result );
    if( ret != 0 || result == nullptr )
    {
        LOG_WRN( "Unable to resolve MQTT broker %s err: %d", CONFIG_MQTT_BROKER_HOSTNAME, ret );
        return MQTT_CONNECTION_DNS_FAILED;
    }

    m_broker = {};
    auto* broker = reinterpret_cast<struct net_sockaddr_in*>( &m_broker );
    broker->sin_family = NET_AF_INET;
    broker->sin_port = net_htons( CONFIG_MQTT_BROKER_PORT );
    broker->sin_addr = reinterpret_cast<const struct net_sockaddr_in*>( result->ai_addr )->sin_addr;
    zsock_freeaddrinfo( result );
    return MQTT_CONNECTION_OK;
}

int MqttConnection::openSession()
{
    int ret = resolveBroker();
    if( ret != MQTT_CONNECTION_OK )
    {
        return ret;
    }

    char address[NET_IPV4_ADDR_LEN] = { 0 };
    net_addr_ntop( NET_AF_INET, &reinterpret_cast<struct net_sockaddr_in*>( &m_broker )->sin_addr, address,
                   sizeof( address ) );
    LOG_INF( "Connecting to MQTT broker %s (%s:%d%s)", CONFIG_MQTT_BROKER_HOSTNAME, address, CONFIG_MQTT_BROKER_PORT,
             IS_ENABLED( CONFIG_MQTT_LIB_TLS ) ? ", TLS" : "" );

    atomic_clear_bit( &m_flags, FLAG_CONNACK_RECEIVED );
    atomic_clear_bit( &m_flags, FLAG_CONNECTED );
    // Anything unacknowledged belonged to the previous session.
    clearPendingAck( 0 );

    ret = mqtt_connect( &m_client );
    if( ret != 0 )
    {
        LOG_WRN( "MQTT connect to %s failed err: %d", address, ret );
        return MQTT_CONNECTION_CONNECT_FAILED;
    }

    // The TCP connection is up and CONNECT is sent; wait for CONNACK.
    const int64_t deadline = k_uptime_get() + kConnackTimeoutMs;
    while( !atomic_test_bit( &m_flags, FLAG_CONNACK_RECEIVED ) )
    {
        const int64_t remaining = deadline - k_uptime_get();
        if( remaining <= 0 )
        {
            LOG_WRN( "MQTT broker did not answer within %d s", static_cast<int>( kConnackTimeoutMs / MSEC_PER_SEC ) );
            closeSession( false );
            return MQTT_CONNECTION_TIMEOUT;
        }

        ret = pollSocket( static_cast<int>( remaining ) );
        if( ret > 0 )
        {
            ret = mqtt_input( &m_client );
        }
        if( ret < 0 )
        {
            closeSession( false );
            // A refused CONNACK also ends here; the event handler logged why.
            return atomic_test_bit( &m_flags, FLAG_CONNACK_RECEIVED ) ? MQTT_CONNECTION_REJECTED
                                                                     : MQTT_CONNECTION_CONNECT_FAILED;
        }
    }

    if( !isConnected() )
    {
        closeSession( false );
        return MQTT_CONNECTION_REJECTED;
    }

    LOG_INF( "MQTT connected to %s", CONFIG_MQTT_BROKER_HOSTNAME );
    publish( m_availabilityTopic, kOnline, sizeof( kOnline ) - 1, MqttQos::AT_LEAST_ONCE, true );
    return MQTT_CONNECTION_OK;
}

void MqttConnection::serviceSession()
{
    while( isConnected() && atomic_test_bit( &m_flags, FLAG_WANTED ) )
    {
        // When WiFi drops, the TCP connection can look alive for minutes.
        // Drop the session at once instead, so publish() fails fast rather
        // than handing readings to a dead socket, and reconnect once the
        // network is back.
        if( !networkReady() )
        {
            LOG_WRN( "Network lost, closing the MQTT connection" );
            closeSession( false );
            return;
        }
        if( pendingAckOverdue() )
        {
            LOG_WRN( "MQTT broker did not acknowledge a message within %d s",
                     static_cast<int>( kPubackTimeoutMs / MSEC_PER_SEC ) );
            closeSession( false );
            return;
        }

        int timeoutMs = mqtt_keepalive_time_left( &m_client );
        if( timeoutMs < 0 || timeoutMs > kPollSliceMs )
        {
            timeoutMs = kPollSliceMs;
        }

        int ret = pollSocket( timeoutMs );
        if( ret > 0 )
        {
            // PUBACKs, PINGRESPs and a DISCONNECT from the broker.
            ret = mqtt_input( &m_client );
        }
        if( ret < 0 )
        {
            LOG_WRN( "MQTT connection lost err: %d", ret );
            closeSession( false );
            return;
        }

        // mqtt_live() sends a PINGREQ whenever the keepalive is due. A ping
        // still unanswered when the next one goes out means the broker or
        // the path to it is gone, even if TCP hasn't noticed yet.
        if( m_client.unacked_ping > 1 )
        {
            LOG_WRN( "MQTT broker stopped answering keepalives" );
            closeSession( false );
            return;
        }
        ret = mqtt_live( &m_client );
        if( ret != 0 && ret != -EAGAIN )
        {
            LOG_WRN( "MQTT keepalive failed err: %d", ret );
            closeSession( false );
            return;
        }
    }

    if( isConnected() )
    {
        // disconnect() was called.
        closeSession( true );
    }
}

void MqttConnection::closeSession( bool graceful )
{
    if( graceful && isConnected() )
    {
        // A clean DISCONNECT suppresses the last will, so say it ourselves.
        publish( m_availabilityTopic, kOffline, sizeof( kOffline ) - 1, MqttQos::AT_LEAST_ONCE, true );
        atomic_clear_bit( &m_flags, FLAG_CONNECTED );
        if( mqtt_disconnect( &m_client, nullptr ) == 0 )
        {
            LOG_INF( "MQTT disconnected" );
            return;
        }
    }

    atomic_clear_bit( &m_flags, FLAG_CONNECTED );
    mqtt_abort( &m_client );
}

int MqttConnection::pollSocket( int timeoutMs )
{
    struct zsock_pollfd fd = {};
    fd.fd = socketFd();
    fd.events = ZSOCK_POLLIN;

    int ret = zsock_poll( &fd, 1, timeoutMs );
    if( ret < 0 )
    {
        return -errno;
    }
    if( ret == 0 )
    {
        return 0;
    }
    // Read whatever arrived first, such as a refused CONNACK, even if the
    // broker closed the connection right after sending it.
    if( ( fd.revents & ZSOCK_POLLIN ) != 0 )
    {
        return 1;
    }
    return -ENOTCONN;
}

void MqttConnection::trackPendingAck( uint16_t messageId )
{
    // Only the oldest outstanding message is timed; that is enough to tell
    // whether the broker is still answering.
    k_spinlock_key_t key = k_spin_lock( &m_ackLock );
    if( m_pendingAckId == 0 )
    {
        m_pendingAckId = messageId;
        m_pendingAckSinceMs = k_uptime_get();
    }
    k_spin_unlock( &m_ackLock, key );
}

void MqttConnection::clearPendingAck( uint16_t messageId )
{
    // messageId 0 clears whatever is pending.
    k_spinlock_key_t key = k_spin_lock( &m_ackLock );
    if( messageId == 0 || messageId == m_pendingAckId )
    {
        m_pendingAckId = 0;
    }
    k_spin_unlock( &m_ackLock, key );
}

bool MqttConnection::pendingAckOverdue()
{
    k_spinlock_key_t key = k_spin_lock( &m_ackLock );
    const bool overdue = m_pendingAckId != 0 && ( k_uptime_get() - m_pendingAckSinceMs ) > kPubackTimeoutMs;
    k_spin_unlock( &m_ackLock, key );
    return overdue;
}

void MqttConnection::onMqttEvent( const struct mqtt_evt& evt )
{
    switch( evt.type )
    {
    case MQTT_EVT_CONNACK:
        atomic_set_bit( &m_flags, FLAG_CONNACK_RECEIVED );
        if( evt.result == 0 )
        {
            atomic_set_bit( &m_flags, FLAG_CONNECTED );
        }
        else
        {
            LOG_ERR( "MQTT broker refused the connection, code: %d", evt.result );
            if( evt.result == MQTT_BAD_USER_NAME_OR_PASSWORD || evt.result == MQTT_NOT_AUTHORIZED )
            {
                LOG_ERR( "Check CONFIG_MQTT_BROKER_USERNAME and CONFIG_MQTT_BROKER_PASSWORD" );
            }
        }
        break;

    case MQTT_EVT_DISCONNECT:
        atomic_clear_bit( &m_flags, FLAG_CONNECTED );
        LOG_DBG( "MQTT session closed err: %d", evt.result );
        break;

    case MQTT_EVT_PUBACK:
        clearPendingAck( evt.param.puback.message_id );
        if( evt.result != 0 )
        {
            LOG_WRN( "MQTT broker rejected message %u err: %d", evt.param.puback.message_id, evt.result );
        }
        else
        {
            LOG_DBG( "MQTT broker acknowledged message %u", evt.param.puback.message_id );
        }
        break;

    default:
        break;
    }
}

void MqttConnection::workerEntry( void* self, void* unused1, void* unused2 )
{
    ARG_UNUSED( unused1 );
    ARG_UNUSED( unused2 );
    static_cast<MqttConnection*>( self )->runWorker();
}

void MqttConnection::mqttEventHandler( struct mqtt_client* client, const struct mqtt_evt* evt )
{
    if( s_instance != nullptr && client == &s_instance->m_client && evt != nullptr )
    {
        s_instance->onMqttEvent( *evt );
    }
}
