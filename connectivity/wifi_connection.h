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

#include "../interfaces/iwifi.h"

#include <zephyr/kernel.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/sys/atomic.h>

enum WifiConnectionError
{
    WIFI_CONNECTION_OK = 0,
    WIFI_CONNECTION_NO_IFACE = -1,
    WIFI_CONNECTION_NO_CREDENTIALS = -2,
    WIFI_CONNECTION_REQUEST_FAILED = -3,
    WIFI_CONNECTION_TIMEOUT = -4,
    WIFI_CONNECTION_REJECTED = -5,
};

/*
 * Station-mode WiFi connection built on Zephyr's WiFi management API.
 * connect() blocks until the access point accepts the connection and DHCP
 * assigns an IPv4 address, or until CONFIG_WIFI_CONNECT_TIMEOUT_SEC passes.
 * If the link drops later, it reconnects every
 * CONFIG_WIFI_RECONNECT_INTERVAL_SEC seconds until disconnect() is called.
 * Only one instance may exist, because Zephyr's event callbacks are plain
 * C functions.
 */
class WifiConnection final : public IWifi
{
  public:
    WifiConnection();
    ~WifiConnection() override;

    int init() override;
    int connect() override;
    int disconnect() override;
    bool isConnected() const override;
    int status( wifi_status_t& status ) override;

  private:
    enum Flag
    {
        FLAG_CONNECTED = 0,
        FLAG_HAS_IPV4,
        FLAG_CONNECT_FAILED,
        FLAG_AUTO_RECONNECT,
    };

    int requestConnect();
    void disablePowerSave();
    void onWifiEvent( uint64_t mgmtEvent, const void* info, size_t infoLength );
    void onIpv4Event( uint64_t mgmtEvent );
    void scheduleReconnect();

    static void wifiEventHandler( struct net_mgmt_event_callback* cb, uint64_t mgmtEvent, struct net_if* iface );
    static void ipv4EventHandler( struct net_mgmt_event_callback* cb, uint64_t mgmtEvent, struct net_if* iface );
    static void reconnectWorkHandler( struct k_work* work );

    static WifiConnection* s_instance;

    struct net_if* m_iface;
    struct net_mgmt_event_callback m_wifiCb;
    struct net_mgmt_event_callback m_ipv4Cb;
    struct k_work_delayable m_reconnectWork;
    struct k_sem m_connectSem;
    atomic_t m_flags;
};
