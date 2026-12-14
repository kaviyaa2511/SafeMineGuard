# Smart MineGuard

### Worker Safety Monitoring and Environmental Hazard Detection System

## Overview

Smart MineGuard is an ESP32-based mine safety monitoring system designed to improve underground worker safety through continuous health monitoring and environmental hazard detection.

The system uses two ESP32 DevKit V1 boards, each responsible for a separate monitoring module. The Worker Monitoring Module tracks vital health parameters and physical emergencies, while the Environmental Monitoring Module monitors surrounding air quality and environmental conditions.

The system evaluates sensor readings against predefined safety thresholds and identifies potentially hazardous conditions.

## System Architecture

The project consists of two independent ESP32 modules:

### 1. Worker Monitoring Module

**Controller:** ESP32 DevKit V1

This module monitors the physical condition and safety of mine workers.

## Circuit Diagram

![Smart MineGuard Circuit](Circuit/circuit.png)

**Figure 1: Smart MineGuard – Dual ESP32 Circuit Simulation**

**Features:**

- Heart Rate Monitoring (BPM)
- Blood Oxygen Saturation (SpO₂)
- Worker Temperature Monitoring
- Fall Detection using MPU6050 accelerometer
- Emergency Panic Button Detection
- UART transmission of worker monitoring data

**Hardware and Inputs:**

| Component                | Purpose                           | GPIO   |
| ------------------------ | --------------------------------- | ------ |
| Heart Rate Potentiometer | Simulated heart rate input        | GPIO34 |
| SpO₂ Potentiometer       | Simulated oxygen saturation input | GPIO35 |
| MPU6050 SDA              | I²C data                          | GPIO21 |
| MPU6050 SCL              | I²C clock                         | GPIO22 |
| Panic Button             | Emergency detection               | GPIO27 |
| UART TX                  | Worker data transmission          | GPIO25 |

The module reads worker parameters, detects potential falls and panic-button activation, and transmits worker data using UART at 9600 baud.

### 2. Environmental Monitoring Module

**Controller:** ESP32 DevKit V1

This module continuously monitors the environmental conditions inside the mine.

**Features:**

- Oxygen Level Monitoring
- Methane Gas Detection
- Carbon Monoxide Detection
- Dust Concentration Monitoring
- Temperature Monitoring
- Humidity Monitoring
- Threshold-based Hazard Identification
- SAFE / UNSAFE Environmental Status

**Hardware and Inputs:**

| Component                    | Purpose                  | GPIO   |
| ---------------------------- | ------------------------ | ------ |
| Oxygen Sensor Input          | Oxygen level monitoring  | GPIO32 |
| Methane Sensor Input         | Methane detection        | GPIO33 |
| Carbon Monoxide Sensor Input | CO detection             | GPIO34 |
| Dust Sensor Input            | Dust concentration       | GPIO35 |
| DHT22                        | Temperature and humidity | GPIO4  |

The module reads analog sensor values through the ESP32 ADC and obtains temperature and humidity readings from the DHT22. It evaluates the readings against predefined safety thresholds and displays detected hazards.

## Communication

The Worker Monitoring Module is configured to transmit data to the Environmental ESP32 using UART.

**Communication configuration:**

- Protocol: UART
- Baud Rate: 9600
- Worker ESP32 TX: GPIO25
- Environmental ESP32 RX: GPIO26
- Common Ground: Required

The transmitted data follows this format:

`HR,SPO2,TEMP,FALL,PANIC`

## Safety Thresholds

The Environmental Monitoring Module uses predefined thresholds for identifying hazardous conditions.

| Parameter       | Warning Threshold |     Critical Threshold |
| --------------- | ----------------: | ---------------------: |
| Oxygen          |       Below 19.5% |              Below 16% |
| Methane         |  At or above 1.0% |       At or above 1.5% |
| Carbon Monoxide |      Above 50 ppm |    At or above 200 ppm |
| Dust            |   Above 1.5 mg/m³ | Not separately defined |
| Temperature     |  At or above 45°C | Not separately defined |
| Humidity        |   At or above 90% | Not separately defined |

The Worker Monitoring Module uses an acceleration magnitude threshold of 2.5g for fall detection.

**Note:** These are prototype software thresholds and should not be treated as certified mine-safety limits. Sensor calibration and validation against applicable safety standards are necessary before real-world deployment.

## Technology Stack

- ESP32 DevKit V1
- Embedded C
- ESP-IDF APIs
- FreeRTOS
- ADC for analog sensor readings
- GPIO for digital input and sensor communication
- I²C for MPU6050 communication
- UART for inter-board data transmission

##
