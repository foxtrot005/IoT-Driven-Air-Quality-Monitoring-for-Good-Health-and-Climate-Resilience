#include <WiFi.h>
#include <HTTPClient.h>
#include <FS.h>
#include <LittleFS.h>
#include <math.h>

#define MQ4_PIN 34
#define MQ135_PIN 32

const int sensor_pins[] = {MQ4_PIN, MQ135_PIN};
int *mq4PinPtr = (int *)&sensor_pins[0];
int *mq135PinPtr = (int *)&sensor_pins[1];

#define RLOAD 10.0f
#define R0_MQ4 9.83f
#define R0_MQ135 10.0f

const char ssid[] = "SURAU AR-RASHIDIN";
const char password[] = "abid9999";
const char apiKey[] = "NRXE9N6V25Y8XRUY";

float mq4Readings[10];
float mq135Readings[10];
float n20History[10];
int reading_index = 0;
const char data_file[] = "/air_quality_4fields.txt";

void setup(void) {
  Serial.begin(115200);
  delay(1000);
  
  Serial.println("IoT-Driven Air Quality Monitoring");
  
  if(!LittleFS.begin(true)){
    Serial.println("LittleFS Failed");
    return;
  }
  
  File filePtr = LittleFS.open(data_file, "w");
  if(filePtr) {
    const char *header = "Timestamp, Methane, CO2, N2O, AQI, Status\n";
    filePtr.write((uint8_t *)header, strlen(header));
    filePtr.close();
  }

  WiFi.begin((char *)ssid, (char *)password);
  int attempts = 0;
  while(WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(500);
    Serial.print(".");
    attempts++;
  }

  Serial.print("WiFi Status: ");
  Serial.println(WiFi.status());  

  if(WiFi.status() == WL_CONNECTED) {
    Serial.print("IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("WiFi FAILED: Check SSID/password");
  } 
  Serial.print("\nWiFi IP: ");
  Serial.println(WiFi.localIP().toString());
  delay(30000);
}

void loop(void) {
  float rawReadings[2] = {0.0f, 0.0f};
  
  int s;
  for(s = 0; s < 2; s++) {
    int *pinPtr = (int *)&sensor_pins[s];
    int i;
    for(i = 0; i < 5; i++) {
      rawReadings[s] += (float)analogRead(*pinPtr);
      delay(20);
    }
    rawReadings[s] /= 5.0f;
  }
  
  Serial.print("RAW ADC MQ4: ");
  Serial.print(rawReadings[0]);
  Serial.print(" | MQ135: ");
  Serial.println(rawReadings[1]);
  
  float methane = getMQ4PPM(rawReadings[0]);
  float co2 = getMQ135PPM(rawReadings[1]);
  float n20 = getN2OPPM(rawReadings[1]);
  
  mq4Readings[reading_index] = methane;
  mq135Readings[reading_index] = co2;
  n20History[reading_index] = n20;
  reading_index = (reading_index + 1) % 10;
  
  float average_methane = 0.0f;
  float average_CO2 = 0.0f;
  float average_N20 = 0.0f;
  
  int i;
  for(i = 0; i < 10; i++) {
    average_methane += mq4Readings[i];
    average_CO2 += mq135Readings[i];
    average_N20 += n20History[i];
  }
  average_methane /= 10.0f;
  average_CO2 /= 10.0f;
  average_N20 /= 10.0f;
  
  float aqi = (average_methane * 0.4f + average_CO2 * 0.4f + average_N20 * 0.2f);
  const char *status = getAQIStatus(aqi);
  
  char buffer[128];
  snprintf(buffer, sizeof(buffer), "Methane:%.0f CO2:%.0f N2O:%.0f AQI:%.0f [%s]\n",
           average_methane, average_CO2, average_N20, aqi, status);
  Serial.print(buffer);
  
  log_data(average_methane, average_CO2, average_N20, aqi, status);  
  
  static unsigned long last_upload = 0;
  if(millis() - last_upload > 15000) {
    send_Thingspeak(average_methane, average_CO2, average_N20, aqi);  
    last_upload = millis();
  }
  
  delay(5000);
}

float getMQ4PPM(float raw) {
  float v = raw * (3.3f / 4095.0f);  
  if(v < 0.05f || v > 3.2f) {
    return 0.0f; 
  }
  float rs = ((3.3f * RLOAD) / v) - RLOAD;
  if(rs < 0.1f) {
    return 0.0f;             
  }
  float ratio = rs / R0_MQ4;
  if(ratio < 0.01f || ratio > 10.0f) {
    return 0.0f;  
  }
  float log_ratio = log10f(ratio);
  return powf(10.0f, (-2.5f * log_ratio + 2.8f));
}

float getMQ135PPM(float raw) {
  float v = raw * (3.3f / 4095.0f);
  if(v < 0.05f || v > 3.2f) {
    return 0.0f;
  }
  float rs = ((3.3f * RLOAD) / v) - RLOAD;
  if(rs < 0.1f) {
    return 0.0f;
  }
  float ratio = rs / R0_MQ135;
  if(ratio < 0.01f || ratio > 10.0f) {
    return 0.0f;
  }
  float log_ratio = log10f(ratio);
  return powf(10.0f, (-2.862f * log_ratio + 3.377f));
}

float getN2OPPM(float raw) {
  float v = raw * (3.3f / 4095.0f);
  if(v < 0.05f || v > 3.2f) {
    return 0.0f;
  }
  float rs = ((3.3f * RLOAD) / v) - RLOAD;
  if(rs < 0.1f) {
    return 0.0f;
  }
  float ratio = rs / R0_MQ135;
  if(ratio < 0.01f || ratio > 10.0f) {
    return 0.0f;
  }
  float log_ratio = log10f(ratio);
  return powf(10.0f, (-2.95f * log_ratio + 3.12f));
}

const char *getAQIStatus(float aqi) {
  if(aqi < 50.0f) return "EXCELLENT";
  else if(aqi < 100.0f) return "GOOD";
  else if(aqi < 150.0f) return "MODERATE";
  else if(aqi < 200.0f) return "POOR";
  else return "HAZARDOUS";
}

void log_data(float m, float c, float n20, float aqi, const char *status) {  
  File filePtr = LittleFS.open(data_file, FILE_APPEND);
  if(filePtr) {
    char line[128];
    snprintf(line, sizeof(line), "%lu,%.0f,%.0f,%.0f,%.0f,%s\n",
             millis()/1000, m, c, n20, aqi, status);
    filePtr.write((uint8_t *)line, strlen(line));
    filePtr.close();
  }
}

void send_Thingspeak(float m, float c, float n20, float aqi) {  
  if(WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    
    char url[512];
    snprintf(url, sizeof(url), 
             "http://api.thingspeak.com/update?api_key=%s&field1=%.0f&field2=%.0f&field3=%.0f&field4=%.0f",
             apiKey, m, c, n20, aqi);
    
    http.begin(url);
    int code = http.GET();
    
    if(code == 200) {
      Serial.println("ThingSpeak OK");
    } else {
      char err[64];
      snprintf(err, sizeof(err), "Error: %d\n", code);
      Serial.print(err);
    }
    http.end();
  }
}  