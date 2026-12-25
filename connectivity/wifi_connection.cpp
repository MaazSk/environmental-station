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

#include "wifi_connection.h"

#include <errno.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/net_event.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/wifi.h>
#include <zephyr/net/wifi_mgmt.h>

LOG_MODULE_REGISTER( wifi_connection, CONFIG_WEATHER_STATION_LOG_LEVEL );

// Credentials come from Kconfig, normally a git-ignored wifi_credentials.conf.
// sizeof() includes the terminating NUL, so an empty string has size 1.
static constexpr size_t kSsidLength = sizeof( CONFIG_WIFI_STA_SSID ) - 1;
static constexpr size_t kPskLength = sizeof( CONFIG_WIFI_STA_PSK ) - 1;

static_assert( kSsidLength <= WIFI_SSID_MAX_LEN, "CONFIG_WIFI_STA_SSID is longer than 32 characters" );
static_assert( kPskLength == 0 || ( kPskLength >= WIFI_PSK_MIN_LEN && kPskLength <= WIFI_PSK_MAX_LEN ),
               "CONFIG_WIFI_STA_PSK must be empty (open network) or 8 to 64 characters" );

static constexpr uint64_t kWifiEvents = NET_EVENT_WIFI_CONNECT_RESULT | NET_EVENT_WIFI_DISCONNECT_RESULT;
static constexpr uint64_t kIpv4Events = NET_EVENT_IPV4_ADDR_ADD | NET_EVENT_IPV4_ADDR_DEL;

WifiConnection* WifiConnection::s_instance = nullptr;

WifiConnection::WifiConnection()
        : m_iface( nullptr ),
          m_wifiCb{},
          m_ipv4Cb{},
          m_reconnectWork{},
          m_connectSem{},
          m_flags( ATOMIC_INIT( 0 ) )
{
    __ASSERT( s_instance == nullptr, "Only one WifiConnection may exist" );
    s_instance = this;
}

WifiConnection::~WifiConnection()
{
    if( m_iface != nullptr )
    {
        net_mgmt_del_event_callback( &m_wifiCb );
        net_mgmt_del_event_callback( &m_ipv4Cb );
        k_work_cancel_delayable( &m_reconnectWork );
    }
    s_instance = nullptr;
}

int WifiConnection::init()
{
    m_iface = net_if_get_wifi_sta();
    if( m_iface == nullptr )
    {
        m_iface = net_if_get_first_wifi();
    }
    if( m_iface == nullptr )
    {
        LOG_ERR( "No WiFi interface found" );
        return WIFI_CONNECTION_NO_IFACE;
    }

    k_sem_init( &m_connectSem, 0, 1 );
    k_work_init_delayable( &m_reconnectWork, reconnectWorkHandler );

    net_mgmt_init_event_callback( &m_wifiCb, wifiEventHandler, kWifiEvents );
    net_mgmt_add_event_callback( &m_wifiCb );
    net_mgmt_init_event_callback( &m_ipv4Cb, ipv4EventHandler, kIpv4Events );
    net_mgmt_add_event_callback( &m_ipv4Cb );

    // DHCP waits for the link to come up, and restarts by itself after
    // every reconnect, so it only needs starting once.
    net_dhcpv4_start( m_iface );

    LOG_DBG( "WiFi interface is ready to use" );
    return WIFI_CONNECTION_OK;
}

int WifiConnection::connect()
{
    if( m_iface == nullptr )
    {
        LOG_ERR( "WiFi is not initialized" );
        return WIFI_CONNECTION_NO_IFACE;
    }
    if( kSsidLength == 0 )
    {
        LOG_WRN( "No WiFi SSID set, see wifi_credentials.conf.example" );
        return WIFI_CONNECTION_NO_CREDENTIALS;
    }
    if( isConnected() )
    {
        return WIFI_CONNECTION_OK;
    }

    k_sem_reset( &m_connectSem );
    atomic_clear_bit( &m_flags, FLAG_CONNECT_FAILED );
    atomic_set_bit( &m_flags, FLAG_AUTO_RECONNECT );

    int ret = requestConnect();
    if( ret != WIFI_CONNECTION_OK )
    {
        scheduleReconnect();
        return ret;
    }

    // Woken by a rejected connection or by DHCP assigning an address.
    if( k_sem_take( &m_connectSem, K_SECONDS( CONFIG_WIFI_CONNECT_TIMEOUT_SEC ) ) != 0 )
    {
        LOG_WRN( "WiFi did not come up within %d s, retrying in the background", CONFIG_WIFI_CONNECT_TIMEOUT_SEC );
        return WIFI_CONNECTION_TIMEOUT;
    }
    if( atomic_test_bit( &m_flags, FLAG_CONNECT_FAILED ) )
    {
        return WIFI_CONNECTION_REJECTED;
    }
    return WIFI_CONNECTION_OK;
}

int WifiConnection::disconnect()
{
    if( m_iface == nullptr )
    {
        return WIFI_CONNECTION_NO_IFACE;
    }

    atomic_clear_bit( &m_flags, FLAG_AUTO_RECONNECT );
    k_work_cancel_delayable( &m_reconnectWork );

    if( !atomic_test_bit( &m_flags, FLAG_CONNECTED ) )
    {
        return WIFI_CONNECTION_OK;
    }

    int ret = net_mgmt( NET_REQUEST_WIFI_DISCONNECT, m_iface, nullptr, 0 );
    if( ret != 0 )
    {
        LOG_ERR( "WiFi disconnect request failed err: %d", ret );
        return WIFI_CONNECTION_REQUEST_FAILED;
    }
    return WIFI_CONNECTION_OK;
}

bool WifiConnection::isConnected() const
{
    return atomic_test_bit( &m_flags, FLAG_CONNECTED ) && atomic_test_bit( &m_flags, FLAG_HAS_IPV4 );
}

int WifiConnection::status( wifi_status_t& status )
{
    status = wifi_status_t{};
    if( m_iface == nullptr )
    {
        return WIFI_CONNECTION_NO_IFACE;
    }

    status.connected = atomic_test_bit( &m_flags, FLAG_CONNECTED );
    status.hasIpv4 = atomic_test_bit( &m_flags, FLAG_HAS_IPV4 );

    if( status.hasIpv4 )
    {
        struct net_in_addr* addr = net_if_ipv4_get_global_addr( m_iface, NET_ADDR_PREFERRED );
        if( addr != nullptr )
        {
            net_addr_ntop( NET_AF_INET, addr, status.ipv4, sizeof( status.ipv4 ) );
        }
    }

    if( status.connected )
    {
        struct wifi_iface_status ifaceStatus = {};
        if( net_mgmt( NET_REQUEST_WIFI_IFACE_STATUS, m_iface, &ifaceStatus, sizeof( ifaceStatus ) ) == 0 )
        {
            status.rssi = ifaceStatus.rssi;
        }
    }
    return WIFI_CONNECTION_OK;
}

int WifiConnection::requestConnect()
{
    struct wifi_connect_req_params params = {};
    params.ssid = reinterpret_cast<const uint8_t*>( CONFIG_WIFI_STA_SSID );
    params.ssid_length = kSsidLength;
    params.psk = reinterpret_cast<const uint8_t*>( CONFIG_WIFI_STA_PSK );
    params.psk_length = kPskLength;
    params.security = ( kPskLength == 0 ) ? WIFI_SECURITY_TYPE_NONE : WIFI_SECURITY_TYPE_PSK;
    params.band = WIFI_FREQ_BAND_UNKNOWN;
    params.channel = WIFI_CHANNEL_ANY;
    params.mfp = WIFI_MFP_OPTIONAL;
    params.timeout = SYS_FOREVER_MS;

    LOG_INF( "Connecting to WiFi SSID: %s", CONFIG_WIFI_STA_SSID );
    int ret = net_mgmt( NET_REQUEST_WIFI_CONNECT, m_iface, &params, sizeof( params ) );
    if( ret != 0 )
    {
        LOG_ERR( "WiFi connect request failed err: %d", ret );
        return WIFI_CONNECTION_REQUEST_FAILED;
    }
    return WIFI_CONNECTION_OK;
}

void WifiConnection::disablePowerSave()
{
    // This station is mains-powered, so 802.11 power save buys nothing and
    // costs reliability: the nRF70 drops into power save almost immediately
    // when idle (CONFIG_NRF70_RPU_PS_IDLE_TIMEOUT_MS) and then depends on
    // PS-Poll to fetch frames buffered at the AP. Some AP firmware handles
    // that poorly and eventually drops the association, which shows up as
    // "WiFi disconnected reason: 1" (unspecified) or "reason: 3" (AP
    // leaving) with no actual signal problem. Disabling power save avoids
    // that failure mode entirely.
    struct wifi_ps_params params = {};
    params.enabled = WIFI_PS_DISABLED;
    int ret = net_mgmt( NET_REQUEST_WIFI_PS, m_iface, &params, sizeof( params ) );
    if( ret != 0 )
    {
        LOG_WRN( "Unable to disable WiFi power save err: %d", ret );
    }
}

void WifiConnection::onWifiEvent( uint64_t mgmtEvent, const void* info, size_t infoLength )
{
    int result = 0;
    if( info != nullptr && infoLength >= sizeof( struct wifi_status ) )
    {
        result = static_cast<const struct wifi_status*>( info )->status;
    }

    switch( mgmtEvent )
    {
    case NET_EVENT_WIFI_CONNECT_RESULT:
        if( result != 0 )
        {
            LOG_ERR( "WiFi connection rejected err: %d", result );
            atomic_set_bit( &m_flags, FLAG_CONNECT_FAILED );
            k_sem_give( &m_connectSem );
            scheduleReconnect();
        }
        else
        {
            LOG_INF( "WiFi connected, waiting for an IPv4 address" );
            atomic_set_bit( &m_flags, FLAG_CONNECTED );
            disablePowerSave();
        }
        break;

    case NET_EVENT_WIFI_DISCONNECT_RESULT:
        LOG_WRN( "WiFi disconnected reason: %d", result );
        atomic_clear_bit( &m_flags, FLAG_CONNECTED );
        atomic_clear_bit( &m_flags, FLAG_HAS_IPV4 );
        scheduleReconnect();
        break;

    default:
        break;
    }
}

void WifiConnection::onIpv4Event( uint64_t mgmtEvent )
{
    if( mgmtEvent == NET_EVENT_IPV4_ADDR_ADD )
    {
        atomic_set_bit( &m_flags, FLAG_HAS_IPV4 );
        char ipv4[NET_IPV4_ADDR_LEN] = { 0 };
        struct net_in_addr* addr = net_if_ipv4_get_global_addr( m_iface, NET_ADDR_PREFERRED );
        if( addr != nullptr )
        {
            net_addr_ntop( NET_AF_INET, addr, ipv4, sizeof( ipv4 ) );
        }
        LOG_INF( "WiFi got IPv4 address %s", ipv4 );
        k_sem_give( &m_connectSem );
    }
    else if( mgmtEvent == NET_EVENT_IPV4_ADDR_DEL )
    {
        atomic_clear_bit( &m_flags, FLAG_HAS_IPV4 );
    }
}

void WifiConnection::scheduleReconnect()
{
    if( atomic_test_bit( &m_flags, FLAG_AUTO_RECONNECT ) )
    {
        k_work_reschedule( &m_reconnectWork, K_SECONDS( CONFIG_WIFI_RECONNECT_INTERVAL_SEC ) );
    }
}

void WifiConnection::wifiEventHandler( struct net_mgmt_event_callback* cb, uint64_t mgmtEvent, struct net_if* iface )
{
    ARG_UNUSED( iface );
    if( s_instance != nullptr )
    {
        s_instance->onWifiEvent( mgmtEvent, cb->info, cb->info_length );
    }
}

void WifiConnection::ipv4EventHandler( struct net_mgmt_event_callback* cb, uint64_t mgmtEvent, struct net_if* iface )
{
    ARG_UNUSED( cb );
    if( s_instance != nullptr && iface == s_instance->m_iface )
    {
        s_instance->onIpv4Event( mgmtEvent );
    }
}

void WifiConnection::reconnectWorkHandler( struct k_work* work )
{
    ARG_UNUSED( work );
    if( s_instance == nullptr || !atomic_test_bit( &s_instance->m_flags, FLAG_AUTO_RECONNECT ) ||
        atomic_test_bit( &s_instance->m_flags, FLAG_CONNECTED ) )
    {
        return;
    }
    if( s_instance->requestConnect() != WIFI_CONNECTION_OK )
    {
        s_instance->scheduleReconnect();
    }
}
