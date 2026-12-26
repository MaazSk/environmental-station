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
target_sources_ifdef(CONFIG_LED_MATRIX app PRIVATE drivers/max7219/max7219_matrix.cpp
                                                   display/matrix_font.cpp
                                                   display/text_scroller.cpp
                                                   display/env_display.cpp)

# Embed the MQTT broker's CA certificate(s) so the firmware can check the
# broker's TLS certificate.
if(CONFIG_MQTT_LIB_TLS)
  get_filename_component(mqtt_ca_file "${CONFIG_MQTT_BROKER_CA_CERT_FILE}" ABSOLUTE
                         BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
  if(NOT EXISTS ${mqtt_ca_file})
    message(FATAL_ERROR "CONFIG_MQTT_BROKER_CA_CERT_FILE not found: ${mqtt_ca_file}")
  endif()
  generate_inc_file_for_target(app ${mqtt_ca_file}
                               ${ZEPHYR_BINARY_DIR}/include/generated/mqtt_ca_certificate.inc)
endif()
