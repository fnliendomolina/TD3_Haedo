#include <Arduino.h>
#include <DHT.h>
#include <WiFi.h>
#include <WiFiUdp.h>

// ======================================================
// CONFIGURACIÓN DEL SENSOR
// ======================================================

#define DHT_PIN 4
#define LED_PIN 2
#define DHT_TYPE DHT11
#define OUTPUT_PIN 16

DHT dht(DHT_PIN, DHT_TYPE);

// ======================================================
// CONFIGURACIÓN DE RED
// ======================================================

const char* WIFI_SSID = "Fedito";
const char* WIFI_PASSWORD = "$moises$";

//IPAddress SERVER_IP(192, 168, 1, 3);
IPAddress SERVER_IP(172, 24, 109, 235);
const uint16_t SERVER_PORT = 5001;
const uint16_t LOCAL_UDP_PORT = 5006;

WiFiUDP udp;
WiFiClient client;

// ======================================================
// INTERVALO DE LECTURA
// ======================================================

const unsigned long SENSOR_INTERVAL = 5000;
const unsigned long WIFI_RETRY_INTERVAL = 10000;

unsigned long lastSensorRead = 0;
unsigned long lastWifiAttempt = 0;

void connectToWiFi() {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    lastWifiAttempt = millis();
    Serial.println("Conectando a Wi-Fi...");
}

void sendSensorData() {
    float humidity = dht.readHumidity();
    float temperature = dht.readTemperature();

    // Verificar errores de lectura
    if (isnan(humidity) || isnan(temperature))
    {
        Serial.println("Error leyendo el DHT11");
        return;
    }

    Serial.println("--------------------------------");
    Serial.print("Temperatura: ");
    Serial.print(temperature);
    Serial.println(" °C");

    Serial.print("Humedad: ");
    Serial.print(humidity);
    Serial.println(" %");

    if (WiFi.status() != WL_CONNECTED)
    {
        Serial.println("Sin conexión Wi-Fi; no se enviaron los datos");
        return;
    }
    
    String payload = "ID=ESP_WIFI";
    payload += ";TEMP=";
    payload += String(temperature, 1);
    payload += ";HUM=";
    payload += String(humidity, 1);

    if (!udp.beginPacket(SERVER_IP, SERVER_PORT))
    {
        Serial.println("Error iniciando el paquete UDP");
        return;
    }

    udp.write((uint8_t*)payload.c_str(), strlen(payload.c_str()));

    if (udp.endPacket() == 0)
    {
        Serial.println("Error enviando el paquete UDP");
        return;
    }

    // Enviar mensaje terminado en \n
    // Enviar informacion al servidor
    size_t enviados = client.println(payload);

    Serial.print("UDP enviado a ");
    Serial.print(SERVER_IP);
    Serial.print(":");
    Serial.print(SERVER_PORT);
    Serial.print(" -> ");
    Serial.println(payload);
}

void setup() {
  Serial.begin(115200);

    delay(1000);

    Serial.println();
    Serial.println("=================================");
    Serial.println(" ESP32 - DHT11 - UDP CLIENT");
    Serial.println("=================================");

    pinMode(OUTPUT_PIN, OUTPUT);
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(OUTPUT_PIN, LOW);
    digitalWrite(LED_PIN, LOW);
    // Inicializar DHT11
    dht.begin();

    connectToWiFi();
}

// Conectar al servidor TCP
bool conectar_servidor()
{
    if (client.connected())
        return true;

    client.stop();

    Serial.println("Conectando al servidor TCP...");

    if (!client.connect(SERVER_IP, SERVER_PORT))
    {
        Serial.println("Error de conexion TCP");
        return false;
    }

    Serial.println("Conexion TCP establecida");

    return true;
}

void loop() {
    if (WiFi.status() != WL_CONNECTED &&
        millis() - lastWifiAttempt >= WIFI_RETRY_INTERVAL)
    {
        connectToWiFi();
    }

  // --------------------------------------------------
    // Leer sensor periódicamente
    // --------------------------------------------------

    unsigned long currentTime = millis();

    if (currentTime - lastSensorRead >= SENSOR_INTERVAL)
    {
        lastSensorRead = currentTime;

        sendSensorData();
    }

     // Esperar respuesta del servidor
    unsigned long inicio = millis();

    while (millis() - inicio < 2000)
    {
        int packetSize = udp.parsePacket();

        if (packetSize > 0)
        {
            char respuesta[64];

            int len = udp.read(respuesta, sizeof(respuesta) - 1);

            if (len > 0)
            {
                respuesta[len] = '\0';

                Serial.print("Comando recibido: ");
                Serial.println(respuesta);

                if (strcmp(respuesta, "PIN_ON") == 0)
                {
                    digitalWrite(OUTPUT_PIN, LOW);
                    digitalWrite(LED_PIN, HIGH);
                    Serial.println("GPIO 16 ACTIVADO");
                }
                else
                {
                    digitalWrite(OUTPUT_PIN, HIGH);
                    digitalWrite(LED_PIN, LOW);
                    Serial.println("GPIO 16 DESACTIVADO");
                }
            }

            break;
        }

        delay(10);
    }

    delay(10);
}
