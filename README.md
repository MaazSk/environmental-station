# environmental-station

A Zephyr RTOS environmental station application targeting the nRF7002DK and nRF9160DK boards. It reads temperature, humidity, pressure, and air quality (VOC/NOx) over I2C, logs the results periodically and, on the nRF7002DK, publishes them to an MQTT broker such as EMQX every minute.

## Hardware

- **Boards:** nRF7002DK (`nrf7002dk_nrf5340_cpuapp`), nRF9160DK (`nrf9160dk_nrf9160_ns`)
- **Sensors:**
  - SHT40 — temperature & humidity (I2C address `0x44`)
  - BMP280 — pressure & altitude-derived sea level pressure (I2C address `0x76`)
  - SGP41 — VOC & NOx gas index (I2C address `0x59`)

Sensor wiring is defined per board in [boards/](boards/):
- [nrf7002dk_nrf5340_cpuapp.overlay](boards/nrf7002dk_nrf5340_cpuapp.overlay) uses `i2c1`
- [nrf9160dk_nrf9160_ns.overlay](boards/nrf9160dk_nrf9160_ns.overlay) uses `i2c2`

## Project layout

- [app/](app/) — entry point and `WeatherStation` run loop
- [drivers/](drivers/) — per-sensor I2C drivers (`sht40`, `bmp280`, `sgp41`)
- [sensors/](sensors/) — `EnvSensor`, which aggregates all driver readings into one `env_data_t`
- [connectivity/](connectivity/) — `WifiConnection` (station-mode WiFi) and `MqttConnection` (MQTT client) on the nRF7002DK
- [telemetry/](telemetry/) — `TelemetryPublisher`, which turns readings into JSON on this device's MQTT topics
- [interfaces/](interfaces/) — `IEnvSensor`, `IWifi` and `IMqttClient` abstractions
- [models/](models/) — shared data structures (`env_data_t`, `wifi_status_t`)

## Configuration

Project-specific Kconfig options (see [Kconfig](Kconfig)):

- `CONFIG_BMP280_ALTITUDE` — altitude in meters above sea level, used to compute sea level pressure (default `560`)
- `CONFIG_WEATHER_STATION_LOG_LEVEL` — log level for the application (default `3`)
- `CONFIG_CHECK_I2C_ADDRESS` — set to `1` to scan and log all I2C device addresses found on the bus

WiFi options (nRF7002DK only, see [boards/nrf7002dk_nrf5340_cpuapp.conf](boards/nrf7002dk_nrf5340_cpuapp.conf)):

- `CONFIG_WIFI_STA_SSID` / `CONFIG_WIFI_STA_PSK` — network name and WPA2 password (empty password for an open network)
- `CONFIG_WIFI_CONNECT_TIMEOUT_SEC` — how long startup waits for WiFi before reading sensors (default `30`)
- `CONFIG_WIFI_RECONNECT_INTERVAL_SEC` — delay between reconnect attempts after the link drops (default `10`)

MQTT options (nRF7002DK only):

- `CONFIG_MQTT_BROKER_HOSTNAME` / `CONFIG_MQTT_BROKER_PORT` — broker host name (must match its TLS certificate) and port (default `8883`, MQTT over TLS)
- `CONFIG_MQTT_BROKER_CA_CERT_FILE` — PEM file with the CA certificate(s) the broker's certificate must chain to (default [`certs/mqtt_ca.pem`](certs/mqtt_ca.pem))
- `CONFIG_MQTT_BROKER_USERNAME` / `CONFIG_MQTT_BROKER_PASSWORD` — login for the broker's password authentication
- `CONFIG_MQTT_TOPIC_ROOT` — first level(s) of every topic (default `envstation`)
- `CONFIG_MQTT_DEVICE_ID` — device id in topics and the client id; empty uses the WiFi MAC address (default empty)
- `CONFIG_MQTT_PUBLISH_INTERVAL_SEC` — seconds between published readings (default `60`)
- `CONFIG_MQTT_RECONNECT_INTERVAL_SEC` — delay between reconnect attempts to the broker (default `10`)

## WiFi

On the nRF7002DK the station joins a WiFi network at startup, gets an IPv4 address over DHCP and reconnects if the link drops. Sensor readings carry on even if WiFi is down.

Keep your credentials out of the repo:

```sh
cp wifi_credentials.conf.example wifi_credentials.conf   # git ignores this file
# edit wifi_credentials.conf with your SSID and password
```

## MQTT

Once WiFi is up, the station connects to your MQTT broker (EMQX or any MQTT 3.1.1 broker) over TLS on port 8883 with a username and password, publishes the latest reading right away and then every minute, and reconnects by itself if the broker or WiFi drops. It drops the connection within about a second of losing WiFi, or 15 seconds after the broker stops acknowledging readings, and sends a fresh reading as soon as it reconnects. Sensor readings carry on even if MQTT is down.

### Topics

Every board publishes under its own device id, which by default is its WiFi MAC address as 12 lowercase hex digits (for example `f4ce36001a2b`), so several stations can share one broker with no per-device setup:

| Topic | Payload | QoS | Retained |
|---|---|---|---|
| `envstation/<device_id>/telemetry` | JSON reading, see below | 1 | no |
| `envstation/<device_id>/availability` | `online` or `offline` | 1 | yes |

`availability` is set to `online` on every connect. It is also the connection's last will, so the broker sets it to `offline` if the station loses power or drops off the network. The MQTT client id is `envstation-<device_id>`.

To watch every station: `mosquitto_sub -h <broker> -u <user> -P <password> -t 'envstation/+/#' -v`

### Payload

```json
{
  "device_id": "f4ce36001a2b",
  "uptime_s": 3600,
  "temperature_c": 24.31,
  "humidity_pct": 51.20,
  "pressure_hpa": 945.12,
  "sea_level_pressure_hpa": 1010.55,
  "voc_index": 100,
  "nox_index": 1,
  "voc_raw": 31234,
  "nox_raw": 15012,
  "rssi_dbm": -52
}
```

(sent on one line). `uptime_s` is seconds since boot, since the board has no real-time clock; the broker's receive time can serve as the timestamp. `voc_raw` and `nox_raw` are the SGP41's raw signals behind the indexes, and `rssi_dbm` is the WiFi signal strength. If a sensor fails a read, its fields are `null` (SHT40: temperature and humidity; BMP280: both pressures; SGP41: the four VOC and NOx fields) and the rest of the reading is still sent.

### Broker settings

Keep the broker and login out of the repo, the same way as the WiFi credentials:

```sh
cp mqtt_credentials.conf.example mqtt_credentials.conf   # git ignores this file
# edit mqtt_credentials.conf with your broker host, username and password
```

### TLS

The connection is TLS 1.2. The station checks that the broker's certificate is signed by a CA in [`certs/mqtt_ca.pem`](certs/mqtt_ca.pem) and that it matches `CONFIG_MQTT_BROKER_HOSTNAME`, and refuses to connect otherwise, so the password only ever goes to your broker. Use the broker's DNS name, not its IP address.

`certs/mqtt_ca.pem` holds DigiCert Global Root CA (EMQX Cloud Serverless) and DigiCert Global Root G2 (`broker.emqx.io`). For a self-hosted EMQX with its own certificate, put the CA that signed it in a PEM file and set `CONFIG_MQTT_BROKER_CA_CERT_FILE` to its path. The board has no clock, so certificate expiry dates aren't checked.

## WiFi firmware

The nRF70 radio firmware is downloaded separately, once per workspace:

```sh
west blobs fetch nrf_wifi
```

## Building and flashing

From a Zephyr workspace with this repo as the application directory:

```sh
west build -b nrf7002dk/nrf5340/cpuapp . -- -DEXTRA_CONF_FILE="wifi_credentials.conf;mqtt_credentials.conf"
west flash
```

Without `EXTRA_CONF_FILE` the firmware still builds and reads sensors, and logs that no WiFi SSID or MQTT broker is set.

For the nRF9160DK:

```sh
west build -b nrf9160dk/nrf9160/ns .
west flash
```

Monitor output over the board's serial console (e.g. `west espressif monitor` or a terminal at the board's default baud rate) to see logged readings.

## License

MIT — see [LICENSE](LICENSE).
