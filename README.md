# environmental-station

A Zephyr RTOS environmental station application targeting the nRF7002DK and nRF9160DK boards. It reads temperature, humidity, pressure, and air quality (VOC/NOx) over I2C, logs the results periodically, scrolls them across a MAX7219 LED matrix and, on the nRF7002DK, publishes them to an MQTT broker such as EMQX every minute.

## Hardware

- **Boards:** nRF7002DK (`nrf7002dk_nrf5340_cpuapp`), nRF9160DK (`nrf9160dk_nrf9160_ns`)
- **Sensors:**
  - SHT40 — temperature & humidity (I2C address `0x44`)
  - BMP280 — pressure & altitude-derived sea level pressure (I2C address `0x76`)
  - SGP41 — VOC & NOx gas index (I2C address `0x59`)
- **Display:** MAX7219 4-in-1 8x8 LED matrix (32x8) over SPI, see [LED matrix](#led-matrix)

Sensor wiring is defined per board in [boards/](boards/):
- [nrf7002dk_nrf5340_cpuapp.overlay](boards/nrf7002dk_nrf5340_cpuapp.overlay) uses `i2c1`
- [nrf9160dk_nrf9160_ns.overlay](boards/nrf9160dk_nrf9160_ns.overlay) uses `i2c2`

## Project layout

- [app/](app/) — entry point and `WeatherStation` run loop
- [drivers/](drivers/) — per-sensor I2C drivers (`sht40`, `bmp280`, `sgp41`) and `max7219`, an SPI driver for a strip of chained MAX7219 modules
- [display/](display/) — `TextScroller` (scrolls text on the LED matrix from its own thread), `EnvDisplay` (turns readings into that text) and the matrix font
- [sensors/](sensors/) — `EnvSensor`, which aggregates all driver readings into one `env_data_t`
- [connectivity/](connectivity/) — `WifiConnection` (station-mode WiFi) and `MqttConnection` (MQTT client) on the nRF7002DK
- [telemetry/](telemetry/) — `TelemetryPublisher`, which turns readings into JSON on this device's MQTT topics
- [interfaces/](interfaces/) — `IEnvSensor`, `IWifi`, `IMqttClient` and `IMatrixDisplay` abstractions
- [models/](models/) — shared data structures (`env_data_t`, `wifi_status_t`, `matrix_frame_t`)

## Configuration

Project-specific Kconfig options (see [Kconfig](Kconfig)):

- `CONFIG_BMP280_ALTITUDE` — altitude in meters above sea level, used to compute sea level pressure (default `560`)
- `CONFIG_WEATHER_STATION_LOG_LEVEL` — log level for the application (default `3`)
- `CONFIG_CHECK_I2C_ADDRESS` — set to `1` to scan and log all I2C device addresses found on the bus

LED matrix options:

- `CONFIG_LED_MATRIX` — show readings on the MAX7219 LED matrix (default on when the board's overlay has the display)
- `CONFIG_LED_MATRIX_SCROLL_STEP_MS` — milliseconds per one-column scroll step; lower is faster (default `35`)
- `CONFIG_LED_MATRIX_HEADLINE_HOLD_MS` — how long the temperature is held still before each scroll (default `3000`)
- `CONFIG_LED_MATRIX_LAMP_TEST_MS` — milliseconds every LED is lit at startup, to check the wiring (default `2000`, `0` skips it)
- `CONFIG_LED_MATRIX_ROTATE_180` — set if the display is mounted upside down (default off)

Brightness is the `intensity` property (0 to 15, default `4`) of the `max7219` node in the board overlay.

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

## LED matrix

A MAX7219 4-in-1 module (four chained 8x8 modules, 32x8 LEDs) shows the readings. At startup every LED lights for 2 seconds as a lamp test; if they stay dark then, check the wiring and power. Each round holds the temperature still in the middle for 3 seconds, then scrolls a ticker from right to left, each reading behind a small picture:

`[thermometer] 24.3°C   [droplet] 51% RH   [gauge] 1011 hPa   [leaf] AIR GOOD  VOC 100  NOx 1`

The pressure is the sea level pressure. The air quality word comes from the SGP41's VOC index: up to 150 is GOOD, up to 250 FAIR, up to 400 POOR, above that BAD. For about the first minute after power up the gas index algorithm is still learning, and the display says AIR WARMING UP. A sensor that fails a read is left out of that round, and new readings are picked up between rounds, so text never jumps mid-scroll. ENVIRONMENTAL STATION scrolls until the first reading.

`Max7219Matrix` drives the chips itself over SPI (500 kHz), using the `maxim,max7219` devicetree node for the module count and brightness. It assumes the common 4-in-1 (FC-16 style) module, where the block next to DIN is the rightmost one. A MAX7219 starts up dark and forgets its setup whenever it loses power, so the driver sends the setup again every 2 seconds: a display on its own 5 V supply lights up even if it is switched on after the board. If the text comes out upside down, set `CONFIG_LED_MATRIX_ROTATE_180=y`.

### Wiring

The display is on the Arduino header's SPI pins (SPI3) on both boards. It only listens, so MISO (D12) is not used and stays free.

| Display pin | Arduino pin | nRF7002DK | nRF9160DK |
|---|---|---|---|
| DIN | D11 | P1.13 | P0.11 |
| CLK | D13 | P1.15 | P0.13 |
| CS | D10 | P1.12 | P0.10 |
| VCC | — | 5 V supply | 5 V supply |
| GND | GND | GND | GND |

None of these pins is used by the sensors (I2C on D14/D15), the nRF7002 WiFi chip (its QSPI bus and control pins, which include D8), the console UART, the LEDs or the buttons. On the nRF9160DK the board's own external flash shares the SPI3 bus behind a different chip select (P0.25); it is disabled and unused here.

The MAX7219 runs at 5 V and needs about 3.5 V to read a high, while the nRF7002DK's pins run at 1.8 V, so DIN, CLK and CS go through a level shifter such as a TXS0108E:

- **VA** to the board's VDD (1.8 V on the nRF7002DK; the nRF9160DK's VDD follows its IO voltage switch)
- **VB** to the 5 V supply
- **OE** to VA, so the shifter is always on
- **A1 to A3** from D11, D13, D10 and **B1 to B3** to DIN, CLK, CS
- **GND** of the 5 V supply, the shifter, the display and the board connected together

Four modules at full brightness draw far more than the board's 5 V pin can give, so power the display from the separate 5 V supply.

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

## Setting up the workspace

This repo is the west manifest for a whole Zephyr workspace: [west.yml](west.yml) pins the Zephyr version and expects the repo to sit in a folder named `weather-station` inside the workspace. A plain `git clone` names the folder `environmental-station`, so give the folder name when you clone.

You need Python 3, CMake, Ninja, dtc and Git, as in Zephyr's [Getting Started Guide](https://docs.zephyrproject.org/latest/develop/getting_started/index.html), and SEGGER J-Link and nRF Util to flash the boards.

```sh
mkdir envstation-workspace && cd envstation-workspace
python3 -m venv .venv && source .venv/bin/activate
pip install west

git clone https://github.com/MaazSk/environmental-station.git weather-station
west init -l weather-station      # use this repo's west.yml as the manifest
west update                       # download the pinned Zephyr and its modules
west zephyr-export
pip install -r zephyr/scripts/requirements.txt
west sdk install                  # Zephyr SDK (toolchains), if you don't have it yet
west blobs fetch nrf_wifi         # nRF70 WiFi firmware, needed for the nRF7002DK
```

The workspace then holds `weather-station/` (this repo) beside `zephyr/` and `modules/`. The CI build in [.github/workflows/build.yml](.github/workflows/build.yml) sets up the same layout.

## Building and flashing

Run these from the `weather-station` folder. For the nRF7002DK:

```sh
cd weather-station
west build -b nrf7002dk/nrf5340/cpuapp . -- -DEXTRA_CONF_FILE="wifi_credentials.conf;mqtt_credentials.conf"
west flash
```

Without `EXTRA_CONF_FILE` the firmware still builds and reads sensors, and logs that no WiFi SSID or MQTT broker is set.

For the nRF9160DK:

```sh
west build -p always -b nrf9160dk/nrf9160/ns .
west flash
```

`-p always` starts the build folder fresh, which you need when switching boards. Set the nRF9160DK's PROG/DEBUG switch to nRF91 before flashing.

Prebuilt firmware for both boards is attached to each [release](https://github.com/MaazSk/environmental-station/releases) as a zip with the `.hex`, `.bin` and `.elf` files. Flash the `.hex` with `nrfutil device program --firmware <file>.hex --options chip_erase_mode=ERASE_ALL`.

## Serial console

The readings are logged on the board's USB serial port (J-Link virtual COM port) at **115200 baud**, 8N1. Both boards show more than one port: the console is the first, lowest-numbered one (`/dev/ttyACM0` on Linux, the lowest COM number on Windows). Open it with the Serial Terminal app in nRF Connect for Desktop, or any terminal:

```sh
screen /dev/ttyACM0 115200
```

## License

MIT — see [LICENSE](LICENSE).
