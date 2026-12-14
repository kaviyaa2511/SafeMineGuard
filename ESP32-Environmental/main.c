#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/adc.h"

#include "esp_log.h"
#include "esp_rom_sys.h"


/* =========================================================
   PIN CONFIGURATION
   ========================================================= */

/* Environmental analog sensors */

#define O2_CHANNEL       ADC1_CHANNEL_4      // GPIO32
#define CH4_CHANNEL      ADC1_CHANNEL_5      // GPIO33
#define CO_CHANNEL       ADC1_CHANNEL_6      // GPIO34
#define DUST_CHANNEL     ADC1_CHANNEL_7      // GPIO35

/* DHT22 */

#define DHT_PIN          GPIO_NUM_4


/* =========================================================
   SAFETY LIMITS
   ========================================================= */

#define MIN_OXYGEN          19.5f
#define CRITICAL_OXYGEN     16.0f

#define HIGH_METHANE        1.0f
#define CRITICAL_METHANE    1.5f

#define HIGH_CO             50.0f
#define CRITICAL_CO         200.0f

#define HIGH_DUST           1.5f

#define HIGH_TEMPERATURE    45.0f
#define HIGH_HUMIDITY       90.0f


/* =========================================================
   TAG
   ========================================================= */

static const char *TAG = "MINEGUARD";


/* =========================================================
   ENVIRONMENTAL DATA STRUCTURE
   ========================================================= */

typedef struct
{
    float oxygen;
    float methane;
    float carbonMonoxide;
    float temperature;
    float humidity;
    float dust;

} EnvironmentalData;


EnvironmentalData environmentalData;


/* =========================================================
   ADC INITIALIZATION
   ========================================================= */

void adc_init(void)
{
    /*
       ESP32 ADC1

       12-bit resolution:
       0 to 4095
    */

    adc1_config_width(ADC_WIDTH_BIT_12);


    /*
       Configure ADC attenuation.

       DB_11 allows a larger input voltage range.
    */

    adc1_config_channel_atten(
        O2_CHANNEL,
        ADC_ATTEN_DB_11
    );

    adc1_config_channel_atten(
        CH4_CHANNEL,
        ADC_ATTEN_DB_11
    );

    adc1_config_channel_atten(
        CO_CHANNEL,
        ADC_ATTEN_DB_11
    );

    adc1_config_channel_atten(
        DUST_CHANNEL,
        ADC_ATTEN_DB_11
    );
}


/* =========================================================
   READ ADC
   ========================================================= */

uint16_t adc_read(adc1_channel_t channel)
{
    return adc1_get_raw(channel);
}


/* =========================================================
   READ OXYGEN
   ========================================================= */

float read_oxygen(void)
{
    uint16_t raw;

    raw = adc_read(O2_CHANNEL);

    /*
       Simulation mapping:

       ADC 0    -> 15%
       ADC 4095 -> 22%
    */

    return 15.0f +
           ((float)raw / 4095.0f) * 7.0f;
}


/* =========================================================
   READ METHANE
   ========================================================= */

float read_methane(void)
{
    uint16_t raw;

    raw = adc_read(CH4_CHANNEL);

    /*
       Simulation mapping:

       ADC 0    -> 0%
       ADC 4095 -> 2%
    */

    return ((float)raw / 4095.0f) * 2.0f;
}


/* =========================================================
   READ CARBON MONOXIDE
   ========================================================= */

float read_carbon_monoxide(void)
{
    uint16_t raw;

    raw = adc_read(CO_CHANNEL);

    /*
       MQ-7 simulation mapping:

       ADC 0    -> 0 ppm
       ADC 4095 -> 250 ppm
    */

    return ((float)raw / 4095.0f) * 250.0f;
}


/* =========================================================
   READ DUST
   ========================================================= */

float read_dust(void)
{
    uint16_t raw;

    raw = adc_read(DUST_CHANNEL);

    /*
       Simulation mapping:

       ADC 0    -> 0 mg/m3
       ADC 4095 -> 3 mg/m3
    */

    return ((float)raw / 4095.0f) * 3.0f;
}


/* =========================================================
   DHT WAIT FOR LEVEL
   ========================================================= */

static bool dht_wait_for_level(
    int level,
    uint32_t timeout_us
)
{
    uint32_t elapsed = 0;

    while (gpio_get_level(DHT_PIN) != level)
    {
        if (elapsed >= timeout_us)
        {
            return false;
        }

        esp_rom_delay_us(1);

        elapsed++;
    }

    return true;
}


/* =========================================================
   DHT22 START SIGNAL
   ========================================================= */

static void dht_start(void)
{
    /*
       Set DHT pin as output
    */

    gpio_set_direction(
        DHT_PIN,
        GPIO_MODE_OUTPUT
    );


    /*
       Pull LOW for at least 1 ms.

       We use 2 ms.
    */

    gpio_set_level(
        DHT_PIN,
        0
    );

    esp_rom_delay_us(2000);


    /*
       Pull HIGH briefly
    */

    gpio_set_level(
        DHT_PIN,
        1
    );

    esp_rom_delay_us(30);


    /*
       Change pin to input
    */

    gpio_set_direction(
        DHT_PIN,
        GPIO_MODE_INPUT
    );
}


/* =========================================================
   READ ONE DHT22 BYTE
   ========================================================= */

static bool dht_read_byte(uint8_t *value)
{
    int i;

    *value = 0;


    for (i = 0; i < 8; i++)
    {
        /*
           Each bit starts with LOW,
           followed by HIGH.
        */

        if (!dht_wait_for_level(1, 100))
        {
            return false;
        }


        /*
           DHT22:

           ~26-28 us HIGH = 0
           ~70 us HIGH    = 1

           Sample after approximately 40 us.
        */

        esp_rom_delay_us(40);


        if (gpio_get_level(DHT_PIN))
        {
            *value |=
                (1 << (7 - i));
        }


        /*
           Wait for LOW before next bit
        */

        if (!dht_wait_for_level(0, 100))
        {
            return false;
        }
    }

    return true;
}


/* =========================================================
   READ DHT22
   ========================================================= */

static bool dht_read(
    float *temperature,
    float *humidity
)
{
    uint8_t data[5];

    int i;


    /* Start communication */

    dht_start();


    /*
       DHT22 response:

       LOW  ~80 us
       HIGH ~80 us
       LOW  ~80 us
    */

    if (!dht_wait_for_level(0, 100))
    {
        return false;
    }


    if (!dht_wait_for_level(1, 100))
    {
        return false;
    }


    if (!dht_wait_for_level(0, 100))
    {
        return false;
    }


    /*
       Read 5 bytes
    */

    for (i = 0; i < 5; i++)
    {
        if (!dht_read_byte(&data[i]))
        {
            return false;
        }
    }


    /*
       Checksum
    */

    uint8_t checksum =
        data[0] +
        data[1] +
        data[2] +
        data[3];


    if (checksum != data[4])
    {
        return false;
    }


    /*
       Humidity

       DHT22 stores humidity × 10
    */

    uint16_t raw_humidity =
        ((uint16_t)data[0] << 8)
        | data[1];


    *humidity =
        raw_humidity / 10.0f;


    /*
       Temperature
    */

    uint16_t raw_temperature =
        ((uint16_t)(data[2] & 0x7F) << 8)
        | data[3];


    *temperature =
        raw_temperature / 10.0f;


    /*
       Negative temperature
    */

    if (data[2] & 0x80)
    {
        *temperature =
            -*temperature;
    }


    return true;
}


/* =========================================================
   READ ALL ENVIRONMENTAL DATA
   ========================================================= */

void read_environmental_data(void)
{
    float temperature;
    float humidity;


    /*
       Analog sensors
    */

    environmentalData.oxygen =
        read_oxygen();


    environmentalData.methane =
        read_methane();


    environmentalData.carbonMonoxide =
        read_carbon_monoxide();


    environmentalData.dust =
        read_dust();


    /*
       DHT22
    */

    if (
        dht_read(
            &temperature,
            &humidity
        )
    )
    {
        environmentalData.temperature =
            temperature;

        environmentalData.humidity =
            humidity;
    }
    else
    {
        ESP_LOGW(
            TAG,
            "DHT22 reading failed"
        );
    }
}


/* =========================================================
   CHECK ENVIRONMENTAL SAFETY
   ========================================================= */

bool check_environmental_safety(void)
{
    bool unsafe = false;


    if (
        environmentalData.oxygen
        < MIN_OXYGEN
    )
    {
        unsafe = true;
    }


    if (
        environmentalData.methane
        >= HIGH_METHANE
    )
    {
        unsafe = true;
    }


    if (
        environmentalData.carbonMonoxide
        > HIGH_CO
    )
    {
        unsafe = true;
    }


    if (
        environmentalData.dust
        > HIGH_DUST
    )
    {
        unsafe = true;
    }


    if (
        environmentalData.temperature
        >= HIGH_TEMPERATURE
    )
    {
        unsafe = true;
    }


    if (
        environmentalData.humidity
        >= HIGH_HUMIDITY
    )
    {
        unsafe = true;
    }


    return unsafe;
}


/* =========================================================
   DISPLAY ENVIRONMENTAL DATA
   ========================================================= */

void display_environmental_data(void)
{
    printf("\n");

    printf(
        "========================================\n"
    );

    printf(
        "       SMART MINEGUARD ENVIRONMENT\n"
    );

    printf(
        "========================================\n"
    );


    printf(
        "Oxygen          : %.2f %%\n",
        environmentalData.oxygen
    );


    printf(
        "Methane         : %.2f %%\n",
        environmentalData.methane
    );


    printf(
        "Carbon Monoxide : %.2f ppm\n",
        environmentalData.carbonMonoxide
    );


    printf(
        "Temperature     : %.2f C\n",
        environmentalData.temperature
    );


    printf(
        "Humidity        : %.2f %% RH\n",
        environmentalData.humidity
    );


    printf(
        "Dust            : %.2f mg/m3\n",
        environmentalData.dust
    );


    printf(
        "----------------------------------------\n"
    );


    if (check_environmental_safety())
    {
        printf(
            "Environmental Status : UNSAFE\n"
        );
    }
    else
    {
        printf(
            "Environmental Status : SAFE\n"
        );
    }


    printf(
        "========================================\n"
    );
}


/* =========================================================
   DISPLAY HAZARDS
   ========================================================= */

void display_environmental_hazards(void)
{
    bool hazardDetected = false;


    printf(
        "Hazard Analysis:\n"
    );


    /* ---------------- OXYGEN ---------------- */

    if (
        environmentalData.oxygen
        < CRITICAL_OXYGEN
    )
    {
        printf(
            "! CRITICAL LOW OXYGEN\n"
        );

        hazardDetected = true;
    }
    else if (
        environmentalData.oxygen
        < MIN_OXYGEN
    )
    {
        printf(
            "! LOW OXYGEN\n"
        );

        hazardDetected = true;
    }


    /* ---------------- METHANE ---------------- */

    if (
        environmentalData.methane
        >= CRITICAL_METHANE
    )
    {
        printf(
            "! CRITICAL METHANE LEVEL\n"
        );

        hazardDetected = true;
    }
    else if (
        environmentalData.methane
        >= HIGH_METHANE
    )
    {
        printf(
            "! HIGH METHANE LEVEL\n"
        );

        hazardDetected = true;
    }


    /* ---------------- CO ---------------- */

    if (
        environmentalData.carbonMonoxide
        >= CRITICAL_CO
    )
    {
        printf(
            "! SEVERE CO LEVEL\n"
        );

        hazardDetected = true;
    }
    else if (
        environmentalData.carbonMonoxide
        > HIGH_CO
    )
    {
        printf(
            "! ELEVATED CO LEVEL\n"
        );

        hazardDetected = true;
    }


    /* ---------------- DUST ---------------- */

    if (
        environmentalData.dust
        > HIGH_DUST
    )
    {
        printf(
            "! EXCESSIVE DUST\n"
        );

        hazardDetected = true;
    }


    /* ---------------- TEMPERATURE ---------------- */

    if (
        environmentalData.temperature
        >= HIGH_TEMPERATURE
    )
    {
        printf(
            "! EXTREME AMBIENT TEMPERATURE\n"
        );

        hazardDetected = true;
    }


    /* ---------------- HUMIDITY ---------------- */

    if (
        environmentalData.humidity
        >= HIGH_HUMIDITY
    )
    {
        printf(
            "! HIGH HUMIDITY\n"
        );

        hazardDetected = true;
    }


    /* ---------------- NO HAZARDS ---------------- */

    if (!hazardDetected)
    {
        printf(
            "No environmental hazards detected.\n"
        );
    }
}


/* =========================================================
   SENSOR INITIALIZATION
   ========================================================= */

void sensors_init(void)
{
    /*
       Initialize ADC
    */

    adc_init();


    /*
       Initialize DHT22 pin
    */

    gpio_set_direction(
        DHT_PIN,
        GPIO_MODE_INPUT
    );


    ESP_LOGI(
        TAG,
        "Environmental sensors initialized"
    );
}


/* =========================================================
   MAIN
   ========================================================= */

void app_main(void)
{
    /*
       Initialize sensors
    */

    sensors_init();


    printf("\n");

    printf(
        "========================================\n"
    );

    printf(
        "          SMART MINEGUARD\n"
    );

    printf(
        " Environmental Monitoring Started\n"
    );

    printf(
        "========================================\n"
    );


    while (1)
    {
        /*
           Read all sensors
        */

        read_environmental_data();


        /*
           Display sensor values
        */

        display_environmental_data();


        /*
           Display hazards
        */

        display_environmental_hazards();


        /*
           Read every 2 seconds.

           DHT22 should not be read too frequently.
        */

        vTaskDelay(
            pdMS_TO_TICKS(2000)
        );
    }
}
