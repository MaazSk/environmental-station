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

#include "bme280.h"

#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>
#include <cmath>

LOG_MODULE_REGISTER(bme280, LOG_LEVEL_DBG);

// 0xF9, 0xF8, 0xF7 read only       Pressure coordinates
// 0xE0             write only      Reset registers         write 0xB6 to complete reset
// 0xD0             Read only       chip id                 Should be 0x58
// 0xA1 - 0x88      Read only       Calibration
// 0xF5             Read and write  Config                  
// 0xF4             Read and write  Ctrl meas               Bit 5-7 controls oversampling of temperature data   Unused in our scenario
//                                                          Bit 2-4 Controls oversampling of pressure data      Set to 111
//                                                          Bit 0-1 Power mode of device         
// F3               Read only   Bit3 and Bit0               Status register  Bit3 is 1 whenever a conversion is running 
//                                                          and back to 0 when the results are transferred to data registers       
//

constexpr uint8_t BME280_ADDRESS = 0x76;
constexpr uint8_t BME280_RESET_COMMAND = 0xB6;
constexpr uint8_t BME280_RESET_REGISTER = 0xE0;
constexpr uint8_t BME280_CHIP_ID_REGISTER = 0xD0;
constexpr uint8_t BME280_CHIP_ID_VALUE = 0x60;
constexpr uint8_t BMP280_CHIP_ID_VALUE = 0x58;
constexpr uint8_t BMP280_TEMEPRATURE_REGISTER = 0xFA;
constexpr uint8_t BME280_CALIBRATION_START_ADDRESS = 0x88;   //Datasheet page 24 Table 16
constexpr uint8_t BME280_CALIBRATION_PRESSURE_END_ADDRESS = 0x9F;   // Datasheet page 24 Table 16



BME280::BME280(const struct device* i2c_device) : i2c_dev(i2c_device)
{
    reset();
    k_msleep(1000);
    uint8_t chipId = id();
    if(BME280_CHIP_ID_VALUE == chipId)
        LOG_DBG("BME280 detected");
    else if(BMP280_CHIP_ID_VALUE == chipId)
        LOG_DBG("BMP280 detected");
    else
        LOG_DBG("Unknown Device");
    calibration();
    float tem = 0;
    // temperature(tem);

}

void BME280::reset()
{
    int err = 0;
    uint8_t buf[2] = {BME280_RESET_REGISTER, BME280_RESET_COMMAND};
    err = write(buf, sizeof(buf), BME280_ADDRESS );
    if(err!=0)
    {
        LOG_ERR("Unable to Reset err: %d",err);
    }
}

int BME280::id()
{
    int err = 0;
    uint8_t chipId = 0;
    // err = read(&chipId,sizeof(chipId),BME280_ADDRESS);
    err = i2c_write_read(i2c_dev,BME280_ADDRESS,&BME280_CHIP_ID_REGISTER,sizeof(BME280_CHIP_ID_REGISTER), &chipId,sizeof(chipId));
    if(err != 0)
    {
        LOG_ERR("Unable to read ID err: %d",err);
        return err;
    }
    LOG_INF("Chip id is: 0x%x",chipId);
    return chipId;
    
}

int BME280::pressure(float &pressure)
{
    int err;


    return 0;
}

int BME280::temperature( float& tempera )
{
    int err;
    uint8_t temp[3] = {0};
    uint8_t reg = 0xF4;
    uint8_t val = 0x27;
    uint8_t buf[2] = {reg, val};
    err = i2c_write(i2c_dev,buf,sizeof(buf),BME280_ADDRESS);
    if(err != 0)
    {
        LOG_ERR("Unable to wrie temperature ctrl reg, err: %d",err);
    }
    k_msleep(1000);
    err = i2c_write_read(i2c_dev, BME280_ADDRESS, &BMP280_TEMEPRATURE_REGISTER, sizeof(BMP280_TEMEPRATURE_REGISTER), temp,sizeof(temp));
    if(err != 0)
    {
        LOG_ERR("Unable to read temperature, err: %d",err);
    }
    uint32_t adcT = ((uint32_t)temp[0] << 12) |
                ((uint32_t)temp[1] << 4)  |
                ((uint32_t)temp[2] >> 4);
    LOG_INF("temp raw: %02x %02x %02x", temp[0], temp[1], temp[2]);
    int32_t var1, var2, t_fine;

    var1 = ((((adcT >> 3) - ((int32_t)digT1 << 1))) * ((int32_t)digT2)) >> 11;

    var2 = (((((adcT >> 4) - ((int32_t)digT1)) *
              ((adcT >> 4) - ((int32_t)digT1))) >> 12) *
            ((int32_t)digT3)) >> 14;

    t_fine = var1 + var2;

    tempera =  (t_fine * 5 + 128) >> 8;
    tempera = tempera / 100.0f;
    LOG_INF("adcT = %u", adcT);
    LOG_INF("t_fine = %d", t_fine);
    LOG_INF("Temperature is: %f",tempera);
    return 0;
}

int BME280::calibration()
{
    int err;
    uint8_t buf[24] = {0};

    err = i2c_write_read(i2c_dev, BME280_ADDRESS, &BME280_CALIBRATION_START_ADDRESS, sizeof(BME280_CALIBRATION_START_ADDRESS), buf, sizeof(buf) );
    if(err!=0)
    {
        LOG_ERR("Unable to read calibration data err: %d",err);
    }
    digT1 = (buf[1] << 8 )| buf[0];
    digT2 = (buf[3] << 8) | buf[2];
    digT3 = (buf[5] << 8) | buf[4];
    digP1 = (buf[7] << 8) | buf[6];
    digP2 = (buf[9] << 8) | buf[8];
    digP3 = (buf[11] << 8) | buf[10];
    digP4 = (buf[13] << 8) | buf[12];
    digP5 = (buf[15] << 8) | buf[14];
    digP6 = (buf[17] << 8) | buf[16];
    digP7 = (buf[19] << 8) | buf[18];
    digP8 = (buf[21] << 8) | buf[20];
    digP9 = (buf[23] << 8) | buf[22];
   
    LOG_INF("digT1= 0x%x",digT1);
    LOG_INF("digT2= 0x%x",digT2);
    LOG_INF("digT3= 0x%x",digT3);
    LOG_INF("digP1= 0x%x",digP1);
    LOG_INF("digP2= 0x%x",digP2);
    LOG_INF("digP3= 0x%x",digP3);
    LOG_INF("digP4= 0x%x",digP4);
    LOG_INF("digP5= 0x%x",digP5);
    LOG_INF("digP6= 0x%x",digP6);
    LOG_INF("digP7= 0x%x",digP7);
    LOG_INF("digP8= 0x%x",digP8);
    LOG_INF("digP9= 0x%x",digP9);
    return 0;
}
int BME280::configure()
{
    int err;

    return 0;
}

int BME280::read(uint8_t *buf, uint32_t numBytes, uint16_t addr)
{
    return i2c_read(i2c_dev,buf, numBytes,addr);
}

int BME280::write(const uint8_t *buf, uint32_t numBytes, uint16_t addr)
{
    return i2c_write(i2c_dev, buf, numBytes,addr);     
}