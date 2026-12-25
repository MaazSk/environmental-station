# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(weather_station)

target_sources(app PRIVATE app/main.cpp
                           app/weather_station.cpp
                           drivers/sht40/sht40.cpp
                           drivers/sgp41/sgp41.cpp
                           sensors/env_sensor.cpp
                           drivers/bmp280/bmp280.cpp
                           sensirion_gas_index_algorithm/sensirion_gas_index_algorithm.c)

target_sources_ifdef(CONFIG_WIFI app PRIVATE connectivity/wifi_connection.cpp)
target_sources_ifdef(CONFIG_MQTT_LIB app PRIVATE connectivity/mqtt_connection.cpp
                                                 telemetry/telemetry_publisher.cpp)
