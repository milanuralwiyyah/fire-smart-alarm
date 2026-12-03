
#define ENABLE_FIRESTORE
#define ENABLE_USER_AUTH

#include <Arduino.h>
#include "secrets.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <time.h>
#include <DHT.h>
#include <FirebaseClient.h>

// Identitas ESP32
#ifndef DEVICE_ID
#define DEVICE_ID "ESP32_001"
#endif

#ifndef CONTROL_DOC_ID
#define CONTROL_DOC_ID "esp32-lab-01"
#endif

// Sensor
#define DHT_PIN 4
#define DHT_TYPE DHT22
#define MQ2_AO 34

// Output
#define LED_RED 25
#define LED_YELLOW 26
#define LED_GREEN 27
#define BUZZER_PIN 13

// Status buzzer dan alarm
volatile bool sirenActive = false;
volatile bool alarmEnabled = true;

// Threshold MQ-2
int thresholdWarning = 450;
int thresholdDanger = 600;

// Threshold suhu DHT22 (nilai awal untuk pengujian prototipe)
float temperatureWarning = 40.0;
float temperatureDanger = 55.0;

// Interval sensor
unsigned long lastSensorRead = 0;
const unsigned long sensorInterval = 5000;

// Interval kontrol alarm
unsigned long lastAlarmCheck = 0;
const unsigned long alarmCheckInterval = 3000;

// DHT
DHT dht(DHT_PIN, DHT_TYPE);

// Firebase
UserAuth user_auth(API_KEY, USER_EMAIL, USER_PASSWORD);
FirebaseApp app;
WiFiClientSecure ssl_client;

using AsyncClient = AsyncClientClass;
AsyncClient aClient(ssl_client);

Firestore::Documents Docs;

// Feedback kontrol yang dikirim kembali ke aplikasi.
volatile bool buzzerOutputActive = false;
String lastProcessedCommand = "";
unsigned long lastFeedbackHeartbeat = 0;
const unsigned long feedbackHeartbeatInterval = 10000;

void sendAlarmFeedback(const char* commandStatus, bool buzzerStatus) {
    time_t now = time(nullptr);
    struct tm timeinfo;
    gmtime_r(&now, &timeinfo);
    char timestamp[30];
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", &timeinfo);

    Values::StringValue statusValue(commandStatus);
    Values::BooleanValue buzzerValue(buzzerStatus);
    Values::TimestampValue lastSeenValue(timestamp);

    Document<Values::Value> feedback("commandStatus", Values::Value(statusValue));
    feedback.add("buzzerStatus", Values::Value(buzzerValue));
    feedback.add("lastSeen", Values::Value(lastSeenValue));

    String path = String("alarm-control/") + CONTROL_DOC_ID;
    PatchDocumentOptions patchOptions(
        DocumentMask("commandStatus,buzzerStatus,lastSeen"),
        DocumentMask(), Precondition());
    Docs.patch(aClient, Firestore::Parent(FIREBASE_PROJECT_ID), path,
               patchOptions, feedback);

    if (aClient.lastError().code() == 0) {
        Serial.print("Feedback ESP32 terkirim: ");
        Serial.println(commandStatus);
    } else {
        Serial.print("Gagal mengirim feedback: ");
        Serial.println(aClient.lastError().message());
    }
}


// Heartbeat tidak mengubah commandStatus agar hasil perintah tetap terlihat di aplikasi.
void sendAlarmHeartbeat() {
    time_t now = time(nullptr);
    struct tm timeinfo;
    gmtime_r(&now, &timeinfo);
    char timestamp[30];
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", &timeinfo);

    Values::BooleanValue buzzerValue(sirenActive && alarmEnabled);
    Values::TimestampValue lastSeenValue(timestamp);
    Document<Values::Value> heartbeat("buzzerStatus", Values::Value(buzzerValue));
    heartbeat.add("lastSeen", Values::Value(lastSeenValue));

    String path = String("alarm-control/") + CONTROL_DOC_ID;
    PatchDocumentOptions patchOptions(
        DocumentMask("buzzerStatus,lastSeen"),
        DocumentMask(), Precondition());
    Docs.patch(aClient, Firestore::Parent(FIREBASE_PROJECT_ID), path,
               patchOptions, heartbeat);
}

// ======================================
// TASK BUZZER TERPISAH
// ======================================

void buzzerTask(void *parameter) {
    const TickType_t bunyi = pdMS_TO_TICKS(100);
    const TickType_t jeda = pdMS_TO_TICKS(250);

    for (;;) {
        if (sirenActive && alarmEnabled) {
            digitalWrite(BUZZER_PIN, HIGH);
            buzzerOutputActive = true;
            vTaskDelay(bunyi);

            digitalWrite(BUZZER_PIN, LOW);
            buzzerOutputActive = false;
            vTaskDelay(jeda);
        } else {
            digitalWrite(BUZZER_PIN, LOW);
            buzzerOutputActive = false;
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
}


// ======================================
// SETUP
// ======================================

void setup() {

    Serial.begin(115200);
    delay(1000);

    dht.begin();

    pinMode(LED_RED, OUTPUT);
    pinMode(LED_YELLOW, OUTPUT);
    pinMode(LED_GREEN, OUTPUT);
    pinMode(BUZZER_PIN, OUTPUT);

    digitalWrite(LED_RED, LOW);
    digitalWrite(LED_YELLOW, LOW);
    digitalWrite(LED_GREEN, LOW);
    digitalWrite(BUZZER_PIN, LOW);

    // Jalankan task buzzer pada core terpisah
    xTaskCreatePinnedToCore(
        buzzerTask,
        "BuzzerTask",
        2048,
        nullptr,
        1,
        nullptr,
        0
    );

    Serial.println();
    Serial.println("=== FIRE SMART ALARM ===");

    Serial.print("Device ID: ");
    Serial.println(DEVICE_ID);

    Serial.print("Dokumen kontrol: alarm-control/");
    Serial.println(CONTROL_DOC_ID);

    // WiFi
    Serial.println("Menghubungkan ke Wi-Fi...");

    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }

    Serial.println();
    Serial.println("Wi-Fi berhasil terhubung!");

    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());

    // Sinkronisasi waktu
    configTime(0, 0, "pool.ntp.org", "time.nist.gov");

    Serial.println("Mengatur waktu...");

    struct tm timeinfo;

    while (!getLocalTime(&timeinfo)) {
        Serial.print(".");
        delay(500);
    }

    Serial.println();
    Serial.println("Waktu berhasil disinkronkan.");

    // Firebase
    ssl_client.setInsecure();

    Serial.println("Menginisialisasi Firebase...");

    initializeApp(aClient, app, getAuth(user_auth));

    app.getApp<Firestore::Documents>(Docs);

    Serial.println("Menunggu Firebase siap...");
}


// ======================================
// MEMBACA INTEGER DARI FIRESTORE
// ======================================

bool readFirestoreInt(String response, const char* fieldName, int &value) {

    int fieldPos = response.indexOf(String("\"") + fieldName + "\"");

    if (fieldPos < 0) return false;

    int valuePos = response.indexOf("\"integerValue\"", fieldPos);

    if (valuePos < 0) return false;

    int colonPos = response.indexOf(':', valuePos);

    if (colonPos < 0) return false;

    int quoteStart = response.indexOf('"', colonPos);

    if (quoteStart < 0) return false;

    int quoteEnd = response.indexOf('"', quoteStart + 1);

    if (quoteEnd < 0) return false;

    String numberText = response.substring(
        quoteStart + 1,
        quoteEnd
    );

    char* endPtr;

    long parsedValue = strtol(numberText.c_str(), &endPtr, 10);

    if (*endPtr != '\0' || parsedValue <= 0 || parsedValue > 4095) {
        return false;
    }

    value = (int)parsedValue;

    return true;
}


// ======================================
// MEMBACA KONTROL ALARM FIREBASE
// ======================================

void checkAlarmControl() {
    if (millis() - lastAlarmCheck < alarmCheckInterval) return;
    lastAlarmCheck = millis();

    String controlPath = String("alarm-control/") + CONTROL_DOC_ID;
    String response = Docs.get(aClient, Firestore::Parent(FIREBASE_PROJECT_ID),
                               controlPath, GetDocumentOptions());

    int fieldPos = response.indexOf("\"alarmEnabled\"");
    int valuePos = response.indexOf("\"booleanValue\"", fieldPos);
    bool newAlarmEnabled = alarmEnabled;
    bool foundAlarmValue = false;

    if (fieldPos >= 0 && valuePos >= 0) {
        int truePos = response.indexOf("true", valuePos);
        int falsePos = response.indexOf("false", valuePos);
        if (truePos >= 0 && (falsePos < 0 || truePos < falsePos)) {
            newAlarmEnabled = true;
            foundAlarmValue = true;
        } else if (falsePos >= 0) {
            newAlarmEnabled = false;
            foundAlarmValue = true;
        }
    }

    if (foundAlarmValue) alarmEnabled = newAlarmEnabled;

    int newWarning;
    int newDanger;
    bool warningOK = readFirestoreInt(response, "thresholdWarning", newWarning);
    bool dangerOK = readFirestoreInt(response, "thresholdDanger", newDanger);
    if (warningOK && dangerOK && newWarning < newDanger) {
        thresholdWarning = newWarning;
        thresholdDanger = newDanger;
    }

    // Flutter mengubah commandStatus menjadi pending saat tombol ditekan.
    int commandPos = response.indexOf("\"commandStatus\"");
    int stringPos = response.indexOf("\"stringValue\"", commandPos);
    if (commandPos >= 0 && stringPos >= 0) {
        int quoteStart = response.indexOf('\"', response.indexOf(':', stringPos) + 1);
        int quoteEnd = quoteStart >= 0 ? response.indexOf('\"', quoteStart + 1) : -1;
        if (quoteStart >= 0 && quoteEnd > quoteStart) {
            String commandStatus = response.substring(quoteStart + 1, quoteEnd);
            if (commandStatus == "pending" && commandStatus != lastProcessedCommand) {
                lastProcessedCommand = commandStatus;
                sendAlarmFeedback("received", sirenActive && alarmEnabled);
                // Status alarm sudah diterapkan pada variabel alarmEnabled.
                sendAlarmFeedback("success", sirenActive && alarmEnabled);
                lastProcessedCommand = "";
            }
        }
    }

    // Heartbeat agar aplikasi dapat mendeteksi perangkat yang tidak merespons.
    if (millis() - lastFeedbackHeartbeat >= feedbackHeartbeatInterval) {
        lastFeedbackHeartbeat = millis();
        sendAlarmHeartbeat();
    }

    Serial.print("Alarm enabled: ");
    Serial.println(alarmEnabled ? "true" : "false");
}


// ======================================
// LOOP UTAMA
// ======================================

void loop() {

    app.loop();
    Docs.loop();

    if (!app.ready()) {
        return;
    }

    checkAlarmControl();

    // Pembacaan sensor setiap 5 detik
    if (millis() - lastSensorRead < sensorInterval) {
        return;
    }

    lastSensorRead = millis();

    float temperature = dht.readTemperature();
    float humidity = dht.readHumidity();

    int smokeValue = analogRead(MQ2_AO);

    // Jika DHT gagal, proses MQ-2 tetap berjalan dan data tetap dikirim.
    bool dhtValid = !isnan(temperature) && !isnan(humidity);

    if (!dhtValid) {
        Serial.println("Gagal membaca DHT! Data MQ-2 tetap diproses.");
        temperature = -1;
        humidity = -1;
    }

    // Validasi pembacaan MQ-2
    if (smokeValue <= 0 || smokeValue > 4095) {
        Serial.println("Gagal membaca MQ-2!");
        Serial.print("Nilai MQ-2 tidak valid: ");
        Serial.println(smokeValue);

        // Indikator sensor bermasalah
        digitalWrite(LED_GREEN, LOW);
        digitalWrite(LED_RED, LOW);
        digitalWrite(LED_YELLOW, HIGH);

        // Jangan mengaktifkan sirene berdasarkan nilai tidak valid
        sirenActive = false;

        return;
    }

    String status;

    // Kondisi MQ-2
    bool smokeWarning = smokeValue >= thresholdWarning;
    bool smokeDanger = smokeValue >= thresholdDanger;

    // Kondisi suhu DHT22 hanya digunakan jika pembacaan valid
    bool tempWarning = dhtValid && temperature >= temperatureWarning;
    bool tempDanger = dhtValid && temperature >= temperatureDanger;

    // Status tertinggi dari sensor yang valid menjadi status sistem.
    if (smokeDanger || tempDanger) {
        status = "Danger";

        digitalWrite(LED_GREEN, LOW);
        digitalWrite(LED_YELLOW, LOW);
        digitalWrite(LED_RED, HIGH);

        sirenActive = true;
    }
    else if (smokeWarning || tempWarning) {
        status = "Warning";

        digitalWrite(LED_GREEN, LOW);
        digitalWrite(LED_YELLOW, HIGH);
        digitalWrite(LED_RED, LOW);

        sirenActive = false;
    }
    else {
        status = "Normal";

        digitalWrite(LED_GREEN, HIGH);
        digitalWrite(LED_YELLOW, LOW);
        digitalWrite(LED_RED, LOW);

        sirenActive = false;
    }

    // MENYIAPKAN DATA FIRESTORE
    // ======================================

    time_t now = time(nullptr);

    String documentId = String(DEVICE_ID) + "_" +
                        String((unsigned long)now);

    String documentPath = "fire-activity/" + documentId;

    struct tm timeinfo;

    gmtime_r(&now, &timeinfo);

    char timestamp[30];

    strftime(
        timestamp,
        sizeof(timestamp),
        "%Y-%m-%dT%H:%M:%SZ",
        &timeinfo
    );

    Values::StringValue deviceId(DEVICE_ID);
    Values::DoubleValue smoke(smokeValue);
    Values::DoubleValue temp(temperature);
    Values::DoubleValue hum(humidity);
    Values::BooleanValue dhtStatus(dhtValid);
    Values::StringValue stat(status);
    Values::TimestampValue ts(timestamp);

    Document<Values::Value> doc(
        "deviceId",
        Values::Value(deviceId)
    );

    doc.add("smoke", Values::Value(smoke));
    doc.add("temperature", Values::Value(temp));
    doc.add("humidity", Values::Value(hum));
    doc.add("dhtValid", Values::Value(dhtStatus));
    doc.add("status", Values::Value(stat));
    doc.add("timestamp", Values::Value(ts));


    // ======================================
    // SERIAL MONITOR
    // ======================================

    Serial.println();
    Serial.println("==============================");
    Serial.println("DATA SENSOR");
    Serial.println("==============================");

    Serial.print("Device ID  : ");
    Serial.println(DEVICE_ID);

    Serial.print("Suhu       : ");
    if (dhtValid) {
        Serial.print(temperature);
        Serial.println(" °C");
    } else {
        Serial.println("Tidak tersedia");
    }

    Serial.print("Kelembapan : ");
    if (dhtValid) {
        Serial.print(humidity);
        Serial.println(" %");
    } else {
        Serial.println("Tidak tersedia");
    }

    Serial.print("DHT valid  : ");
    Serial.println(dhtValid ? "true" : "false");

    Serial.print("MQ-2 AO    : ");
    Serial.println(smokeValue);

    Serial.print("Status     : ");
    Serial.println(status);

    Serial.print("Document ID: ");
    Serial.println(documentId);

    Serial.println("Mengirim data ke Firestore...");


    // ======================================
    // KIRIM DATA KE FIRESTORE
    // ======================================

    String payload = Docs.createDocument(
        aClient,
        Firestore::Parent(FIREBASE_PROJECT_ID),
        documentPath,
        DocumentMask(),
        doc
    );

    if (aClient.lastError().code() == 0) {

        Serial.println("Data berhasil dikirim ke Firestore!");

    } else {

        Serial.print("Gagal mengirim data: ");

        Serial.println(aClient.lastError().message());
    }
}