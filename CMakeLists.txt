# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(weather_station)

target_sources(app PRIVATE app/main.cpp
                           app/weather_station.cpp
                           drivers/sht40/sht40.cpp
                           sensors/env_sensor.cpp
                           drivers/bme280/bme280.cpp)
