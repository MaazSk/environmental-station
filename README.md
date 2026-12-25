# environmental-station

A Zephyr RTOS environmental station application targeting the nRF7002DK and nRF9160DK boards. It reads temperature, humidity, pressure, and air quality (VOC/NOx) over I2C and logs the results periodically.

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
- [connectivity/](connectivity/) — `WifiConnection`, station-mode WiFi on the nRF7002DK
- [interfaces/](interfaces/) — `IEnvSensor` and `IWifi` abstractions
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

## WiFi

On the nRF7002DK the station joins a WiFi network at startup, gets an IPv4 address over DHCP and reconnects if the link drops. Sensor readings carry on even if WiFi is down.

Keep your credentials out of the repo:

```sh
cp wifi_credentials.conf.example wifi_credentials.conf   # git ignores this file
# edit wifi_credentials.conf with your SSID and password
```

The nRF70 radio firmware is downloaded separately, once per workspace:

```sh
west blobs fetch nrf_wifi
```

## Building and flashing

From a Zephyr workspace with this repo as the application directory:

```sh
west build -b nrf7002dk/nrf5340/cpuapp . -- -DEXTRA_CONF_FILE=wifi_credentials.conf
west flash
```

Without `EXTRA_CONF_FILE` the firmware still builds and reads sensors, and logs that no WiFi SSID is set.

For the nRF9160DK:

```sh
west build -b nrf9160dk/nrf9160/ns .
west flash
```

Monitor output over the board's serial console (e.g. `west espressif monitor` or a terminal at the board's default baud rate) to see logged readings.

## License

MIT — see [LICENSE](LICENSE).
