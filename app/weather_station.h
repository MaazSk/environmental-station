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

#include "../sensors/env_sensor.h"

#if defined( CONFIG_WIFI )
#include "../connectivity/wifi_connection.h"
#endif

#if defined( CONFIG_MQTT_LIB )
#include "../connectivity/mqtt_connection.h"
#include "../telemetry/telemetry_publisher.h"
#endif

#if defined( CONFIG_LED_MATRIX )
#include "../display/env_display.h"
#include "../display/text_scroller.h"
#include "../drivers/max7219/max7219_matrix.h"
#endif

class WeatherStation final
{
  public:
    WeatherStation();
    ~WeatherStation() = default;
    int init();
    void run();

  private:
#if defined( CONFIG_WIFI )
    void initWifi();
    void logWifiChange();
#endif
#if defined( CONFIG_MQTT_LIB )
    void initMqtt();
    void publishTelemetryIfDue( const env_data_t& data );
#endif
#if defined( CONFIG_LED_MATRIX )
    void initLedMatrix();
#endif

    EnvSensor m_envSensor;
#if defined( CONFIG_WIFI )
    WifiConnection m_wifiConnection;
    IWifi& m_wifi;
    bool m_wifiWasConnected;
#endif
#if defined( CONFIG_MQTT_LIB )
    MqttConnection m_mqttConnection;
    IMqttClient& m_mqtt;
    TelemetryPublisher m_telemetry;
    int64_t m_nextPublishMs;
#endif
#if defined( CONFIG_LED_MATRIX )
    Max7219Matrix m_max7219Matrix;
    IMatrixDisplay& m_ledMatrix;
    TextScroller m_textScroller;
    EnvDisplay m_envDisplay;
    bool m_ledMatrixReady;
#endif
};
