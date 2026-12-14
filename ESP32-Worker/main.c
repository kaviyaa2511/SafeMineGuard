#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/adc.h"
#include "driver/i2c.h"
#include "driver/uart.h"

#include "esp_log.h"


/* =========================================================
   WORKER ESP32 PIN CONFIGURATION
   ========================================================= */

/* Heart Rate potentiometer */
#define HEART_RATE_ADC       ADC1_CHANNEL_6      // GPIO34

/* SpO2 potentiometer */
#define SPO2_ADC             ADC1_CHANNEL_7      // GPIO35

/* MPU6050 */
#define MPU6050_SDA          GPIO_NUM_21
#define MPU6050_SCL          GPIO_NUM_22

/* Panic button */
#define PANIC_BUTTON_GPIO    GPIO_NUM_27


/* =========================================================
   COMMUNICATION WITH ENVIRONMENTAL ESP32
   =========================================================

   ONE-WAY COMMUNICATION

   Worker ESP32:
       GPIO25 = TX

   Environmental ESP32:
       GPIO26 = RX

   Connections:

       Worker GPIO25 TX
              |
              |
              +-----------------> Environmental GPIO26 RX

       Worker GND
              |
              +-----------------> Environmental GND

   Worker GPIO26 is NOT USED.
   Environmental GPIO25 is NOT USED.

   ========================================================= */

#define ENV_UART            UART_NUM_2

#define ENV_UART_TX         GPIO_NUM_25
#define ENV_UART_BAUD       9600

#define ENV_UART_BUF_SIZE   512


/* =========================================================
   MPU6050
   ========================================================= */

#define MPU6050_ADDR          0x68

#define MPU6050_PWR_MGMT_1    0x6B
#define MPU6050_WHO_AM_I      0x75
#define MPU6050_ACCEL_XOUT_H  0x3B
#define MPU6050_TEMP_OUT_H    0x41

#define I2C_PORT              I2C_NUM_0

#define FALL_THRESHOLD_G      2.5f

#define DEFAULT_TEMPERATURE   36.5f


/* =========================================================
   TAG
   ========================================================= */

static const char *TAG = "MineGuard";


/* =========================================================
   WORKER DATA
   ========================================================= */

typedef struct
{
    float heart_rate;
    float spo2;
    float temperature;

    bool fall_detected;
    bool panic_pressed;

} WorkerData;


/* =========================================================
   HEART RATE
   ========================================================= */

static float read_heart_rate(void)
{
    int value;

    value = adc1_get_raw(HEART_RATE_ADC);

    /*
       Potentiometer:

       0    -> 40 BPM
       4095 -> 160 BPM
    */

    return 40.0f +
           ((float)value / 4095.0f) * 120.0f;
}


/* =========================================================
   SPO2
   ========================================================= */

static float read_spo2(void)
{
    int value;

    value = adc1_get_raw(SPO2_ADC);

    /*
       Potentiometer:

       0    -> 85%
       4095 -> 100%
    */

    return 85.0f +
           ((float)value / 4095.0f) * 15.0f;
}


/* =========================================================
   MPU6050 WRITE
   ========================================================= */

static bool mpu6050_write_register(
    uint8_t reg,
    uint8_t value)
{
    esp_err_t result;

    i2c_cmd_handle_t command =
        i2c_cmd_link_create();

    i2c_master_start(command);

    i2c_master_write_byte(
        command,
        (MPU6050_ADDR << 1) |
        I2C_MASTER_WRITE,
        true
    );

    i2c_master_write_byte(
        command,
        reg,
        true
    );

    i2c_master_write_byte(
        command,
        value,
        true
    );

    i2c_master_stop(command);

    result =
        i2c_master_cmd_begin(
            I2C_PORT,
            command,
            pdMS_TO_TICKS(100)
        );

    i2c_cmd_link_delete(command);

    if (result != ESP_OK)
    {
        ESP_LOGE(
            TAG,
            "MPU6050 write failed: %s",
            esp_err_to_name(result)
        );
    }

    return result == ESP_OK;
}


/* =========================================================
   MPU6050 READ
   ========================================================= */

static bool mpu6050_read(
    uint8_t reg,
    uint8_t *data,
    size_t length)
{
    esp_err_t result;

    if (length == 0)
    {
        return false;
    }

    i2c_cmd_handle_t command =
        i2c_cmd_link_create();

    i2c_master_start(command);

    i2c_master_write_byte(
        command,
        (MPU6050_ADDR << 1) |
        I2C_MASTER_WRITE,
        true
    );

    i2c_master_write_byte(
        command,
        reg,
        true
    );

    i2c_master_start(command);

    i2c_master_write_byte(
        command,
        (MPU6050_ADDR << 1) |
        I2C_MASTER_READ,
        true
    );

    if (length > 1)
    {
        i2c_master_read(
            command,
            data,
            length - 1,
            I2C_MASTER_ACK
        );
    }

    i2c_master_read_byte(
        command,
        data + length - 1,
        I2C_MASTER_NACK
    );

    i2c_master_stop(command);

    result =
        i2c_master_cmd_begin(
            I2C_PORT,
            command,
            pdMS_TO_TICKS(100)
        );

    i2c_cmd_link_delete(command);

    if (result != ESP_OK)
    {
        ESP_LOGE(
            TAG,
            "MPU6050 read failed: %s",
            esp_err_to_name(result)
        );
    }

    return result == ESP_OK;
}


/* =========================================================
   WORKER TEMPERATURE
   ========================================================= */

static float read_temperature(void)
{
    uint8_t raw[2];

    if (!mpu6050_read(
            MPU6050_TEMP_OUT_H,
            raw,
            2))
    {
        return DEFAULT_TEMPERATURE;
    }

    int16_t raw_temp =
        (int16_t)(
            ((uint16_t)raw[0] << 8)
            |
            raw[1]
        );

    return
        ((float)raw_temp / 340.0f)
        +
        36.53f;
}


/* =========================================================
   FALL DETECTION
   ========================================================= */

static bool read_fall(void)
{
    uint8_t raw[6];

    if (!mpu6050_read(
            MPU6050_ACCEL_XOUT_H,
            raw,
            6))
    {
        return false;
    }

    int16_t ax =
        (int16_t)(
            ((uint16_t)raw[0] << 8)
            |
            raw[1]
        );

    int16_t ay =
        (int16_t)(
            ((uint16_t)raw[2] << 8)
            |
            raw[3]
        );

    int16_t az =
        (int16_t)(
            ((uint16_t)raw[4] << 8)
            |
            raw[5]
        );

    /*
       MPU6050 default ±2g

       16384 LSB = 1g
    */

    float gx =
        ax / 16384.0f;

    float gy =
        ay / 16384.0f;

    float gz =
        az / 16384.0f;

    float magnitude =
        sqrtf(
            gx * gx +
            gy * gy +
            gz * gz
        );

    return magnitude > FALL_THRESHOLD_G;
}


/* =========================================================
   PANIC BUTTON
   ========================================================= */

static bool read_panic(void)
{
    /*
       INPUT_PULLUP

       Not pressed = HIGH
       Pressed     = LOW
    */

    return
        gpio_get_level(
            PANIC_BUTTON_GPIO
        ) == 0;
}


/* =========================================================
   GET WORKER DATA
   ========================================================= */

WorkerData get_worker_data(void)
{
    WorkerData data;

    data.heart_rate =
        read_heart_rate();

    data.spo2 =
        read_spo2();

    data.temperature =
        read_temperature();

    data.fall_detected =
        read_fall();

    data.panic_pressed =
        read_panic();

    return data;
}


/* =========================================================
   UART INITIALIZATION
   ========================================================= */

static void environmental_uart_init(void)
{
    const uart_config_t uart_config =
    {
        .baud_rate =
            ENV_UART_BAUD,

        .data_bits =
            UART_DATA_8_BITS,

        .parity =
            UART_PARITY_DISABLE,

        .stop_bits =
            UART_STOP_BITS_1,

        .flow_ctrl =
            UART_HW_FLOWCTRL_DISABLE,

        .source_clk =
            UART_SCLK_DEFAULT
    };


    /*
       IMPORTANT:

       RX IS NOT USED.

       Only GPIO25 is configured as TX.
    */

    uart_driver_install(
        ENV_UART,
        ENV_UART_BUF_SIZE,
        0,
        0,
        NULL,
        0
    );


    uart_param_config(
        ENV_UART,
        &uart_config
    );


    uart_set_pin(
        ENV_UART,

        GPIO_NUM_25,          // TX

        UART_PIN_NO_CHANGE,   // NO RX

        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE
    );


    ESP_LOGI(
        TAG,
        "Worker UART initialized"
    );

    ESP_LOGI(
        TAG,
        "TX = GPIO25"
    );

    ESP_LOGI(
        TAG,
        "RX = NOT USED"
    );
}


/* =========================================================
   SEND WORKER DATA TO ENVIRONMENTAL ESP32
   ========================================================= */

static void send_worker_data(
    WorkerData data)
{
    char message[128];

    /*
       Format:

       HR,SPO2,TEMP,FALL,PANIC

       Example:

       85.50,97.50,36.53,0,0
    */

    snprintf(
        message,
        sizeof(message),

        "%.2f,%.2f,%.2f,%d,%d\n",

        data.heart_rate,
        data.spo2,
        data.temperature,
        data.fall_detected,
        data.panic_pressed
    );


    uart_write_bytes(
        ENV_UART,
        message,
        strlen(message)
    );
}


/* =========================================================
   DISPLAY WORKER DATA
   ========================================================= */

static void display_worker_data(
    WorkerData data)
{
    printf("\n");

    printf(
        "------------- WORKER DATA -------------\n"
    );

    printf(
        "Heart Rate : %.2f BPM\n",
        data.heart_rate
    );

    printf(
        "SpO2       : %.2f %%\n",
        data.spo2
    );

    printf(
        "Temperature: %.2f C\n",
        data.temperature
    );

    printf(
        "Fall       : %d\n",
        data.fall_detected
    );

    printf(
        "Panic      : %d\n",
        data.panic_pressed
    );

    printf(
        "----------------------------------------\n"
    );
}


/* =========================================================
   MPU6050 INITIALIZATION
   ========================================================= */

static void mpu6050_init(void)
{
    i2c_config_t config =
    {
        .mode =
            I2C_MODE_MASTER,

        .sda_io_num =
            MPU6050_SDA,

        .scl_io_num =
            MPU6050_SCL,

        .sda_pullup_en =
            GPIO_PULLUP_ENABLE,

        .scl_pullup_en =
            GPIO_PULLUP_ENABLE,

        .master.clk_speed =
            100000
    };


    esp_err_t err;


    err =
        i2c_param_config(
            I2C_PORT,
            &config
        );


    if (err != ESP_OK)
    {
        ESP_LOGE(
            TAG,
            "I2C configuration failed"
        );

        return;
    }


    err =
        i2c_driver_install(
            I2C_PORT,
            config.mode,
            0,
            0,
            0
        );


    if (err != ESP_OK)
    {
        ESP_LOGE(
            TAG,
            "I2C driver installation failed"
        );

        return;
    }


    /* Wake MPU6050 */

    if (
        mpu6050_write_register(
            MPU6050_PWR_MGMT_1,
            0x00
        )
    )
    {
        uint8_t who_am_i = 0;


        if (
            mpu6050_read(
                MPU6050_WHO_AM_I,
                &who_am_i,
                1
            )
        )
        {
            ESP_LOGI(
                TAG,
                "MPU6050 WHO_AM_I = 0x%02X",
                who_am_i
            );
        }
    }
}


/* =========================================================
   SENSOR INITIALIZATION
   ========================================================= */

static void sensors_init(void)
{
    /* Heart rate */

    adc1_config_width(
        ADC_WIDTH_BIT_12
    );

    adc1_config_channel_atten(
        HEART_RATE_ADC,
        ADC_ATTEN_DB_11
    );


    /* SpO2 */

    adc1_config_channel_atten(
        SPO2_ADC,
        ADC_ATTEN_DB_11
    );


    /* Panic button */

    gpio_set_direction(
        PANIC_BUTTON_GPIO,
        GPIO_MODE_INPUT
    );

    gpio_set_pull_mode(
        PANIC_BUTTON_GPIO,
        GPIO_PULLUP_ONLY
    );


    /* MPU6050 */

    mpu6050_init();


    /* UART */

    environmental_uart_init();
}


/* =========================================================
   MAIN
   ========================================================= */

void app_main(void)
{
    WorkerData worker_data;


    sensors_init();


    printf(
        "\n\n"
        "========================================\n"
        "          SMART MINEGUARD\n"
        "========================================\n"
        "       WORKER ESP32 STARTED\n"
        "========================================\n"
    );


    while (1)
    {
        /*
           Read worker sensors
        */

        worker_data =
            get_worker_data();


        /*
           Display worker data
        */

        display_worker_data(
            worker_data
        );


        /*
           Send worker data to
           Environmental ESP32
        */

        send_worker_data(
            worker_data
        );


        /*
           Emergency messages
        */

        if (worker_data.fall_detected)
        {
            printf(
                "! WARNING: FALL DETECTED\n"
            );
        }


        if (worker_data.panic_pressed)
        {
            printf(
                "! EMERGENCY: PANIC BUTTON PRESSED\n"
            );
        }


        printf(
            "Worker data sent to Environmental ESP32\n"
        );


        printf(
            "========================================\n"
        );


        vTaskDelay(
            pdMS_TO_TICKS(1000)
        );
    }
}
