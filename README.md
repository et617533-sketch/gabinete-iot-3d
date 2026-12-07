# 🏭 Gemelo Digital 3D & Sistema SCADA IoT — Gabinete Industrial

Sistema integral de monitoreo, control térmico automatizado y seguridad industrial para gabinete eléctrico, sincronizado en tiempo real mediante **MQTT sobre WebSockets (WSS)** con un **Gemelo Digital 3D** desarrollado en Three.js.

## 📐 Arquitectura del Sistema

1. **Capa de Control Local (Arduino Nano):** Lectura de sensores ambientales y de humo, control de persianas motorizadas (NEMA 17 + driver A4988), ventilación forzada, iluminación LED interna, pantalla LCD 1602 I2C y enclavamientos físicos de emergencia.
2. **Pasarela IoT (ESP32):** Puente bidireccional UART (`9600 baudios`) ↔ Wi-Fi STA / MQTT (`broker.hivemq.com`), publicación de telemetría JSON y transmisión de comandos remotos y umbrales dinámicos.
3. **Interfaz SCADA & Gemelo 3D (`index.html`):** Visualización tridimensional interactiva en tiempo real, ajuste remoto de umbrales (`T1`, `T2`, `MQ-2`), control de actuadores y exportación de historial.

## 🔌 Asignación de Pines

### Arduino Nano
| Pin | Función | Componente |
| :--- | :--- | :--- |
| `D2` / `D3` | UART SoftwareSerial (`RX` / `TX`) | Comunicación con ESP32 (`D3` con divisor 5V → 3.3V) |
| `D4` / `D5` / `A0` | `STEP` / `DIR` / `ENABLE` | Driver A4988 + Motor NEMA 17 (Persianas 0°–180°) |
| `D6` | Final de carrera (`INPUT_PULLUP`) | Referencia mecánica `0° HOME` |
| `D7` / `D8` / `D9` | Pulsadores físicos | Luz interna, Modo Mantenimiento, Paro de Emergencia |
| `D10` / `D11` | Salidas digitales | Relé Ventiladores / Relé Tira LED interna |
| `D12` / `D13` | Sensor / Selector | Sensor DHT11 / Selector modo Sensor vs. Potenciómetros |
| `A1` / `A6` / `A7` | Entradas analógicas | Temperatura, Humedad, Sensor de Humo/Gas MQ-2 |
| `A2` / `A3` | Indicadores LED | Alerta Emergencia-Humo / Alerta Mantenimiento |
| `A4` / `A5` | Bus I2C (`SDA` / `SCL`) | Display LCD 1602 (`0x27`) |

### ESP32 (Puente MQTT)
| Pin | Función | Conexión |
| :--- | :--- | :--- |
| `GPIO 16` (`RX2`) | Recepción UART desde Nano | Conectado a `D3` del Nano mediante divisor resistivo |
| `GPIO 17` (`TX2`) | Transmisión UART hacia Nano | Conectado directo a `D2` del Nano |
| `GPIO 2` | LED integrado | Estado de enlace Wi-Fi + Broker MQTT |

## 📡 Tópicos MQTT

Con el prefijo configurado (`edwin_gabinete_2026`):
* **`edwin_gabinete_2026/telemetria`** *(ESP32 → Web)*: Trama JSON con temperatura, humedad, nivel MQ-2, ángulo de persianas, estado de ventiladores, luz, mantenimiento y emergencia.
* **`edwin_gabinete_2026/comandos`** *(Web → ESP32)*: Órdenes de luz, mantenimiento, homing `0°`, paro de emergencia, rearme y actualización en vivo de umbrales (`setpoints`).
* **`edwin_gabinete_2026/estado`** *(LWT)*: Estado de conexión del nodo físico (`ONLINE` / `OFFLINE`).

## 🚀 Puesta en Marcha

1. **Firmware:** Abre los archivos en `firmware/`, configura tu `WIFI_SSID` y `WIFI_PASS` en el código del ESP32, y carga cada sketch en su placa correspondiente desde Arduino IDE (requiere librerías `LiquidCrystal_I2C`, `DHT sensor library` y `PubSubClient`).
2. **Panel Web:** Abre la URL de GitHub Pages desde computadora o móvil, despliega la sección **SCADA IoT → En Vivo (Nube / WS)** y pulsa **Conectar**.
