#include <Arduino.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <SPIFFS.h>
#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DNSServer.h>

DNSServer dnsServer;
const byte DNS_PORT = 53;

// --- تعريف البينات (Pins) ---
#define SS_PIN 5
#define RST_PIN 26
#define RELAY_GREEN 32 // الموديول الأخضر
#define LED_RED 25     // الليد الحمراء
#define BUZZER_PIN 12
#define LED_BLUE 13  
unsigned long warningStartTime = 0;
const long warningDuration = 30000;

MFRC522 rfid(SS_PIN, RST_PIN);
LiquidCrystal_I2C lcd(0x27, 16, 2);
AsyncWebServer server(80);

// --- متغيرات التحكم ---
bool timerWarningActive = false; // مفتاح التحذير: لو true يبدأ يزمر ويرعش في الـ loop
bool isAuthorized = false; 
bool rfidDisabled = false; 
int studentCount = 0;
int highScore = 0;
String topStudent = "None";

// دالة تحديث بيانات الشاشة
void updateDisplay() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Students: "); 
  lcd.print(studentCount); 
  lcd.setCursor(0, 1);
  lcd.print("Top:"); 
  lcd.print(topStudent); 
  lcd.print(" ");
  lcd.print(highScore); 
}

void setup() {
  // ده بيخلي أي موقع الموبايل يطلبه يفتح الموقع بتاعك إنتِ فوراً
  
  Serial.println("DNS Server Started");
  Serial.begin(115200);
  
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RELAY_GREEN, OUTPUT);
  pinMode(LED_RED, OUTPUT);

  digitalWrite(RELAY_GREEN, LOW); 
  digitalWrite(LED_RED,LOW); 
  pinMode(LED_BLUE, OUTPUT);
  digitalWrite(LED_BLUE, LOW); // نبدأ وهي مطفية

  tone(BUZZER_PIN, 1500, 100); 
  delay(200); 
  tone(BUZZER_PIN, 1500, 100);
  
  lcd.init(); 
  lcd.backlight();
  lcd.setCursor(0, 0); 
  lcd.print("READY: SCAN RFID");
  
  SPI.begin(); 
  rfid.PCD_Init();
  if(!SPIFFS.begin(true)){
    Serial.println("An Error has occurred while mounting SPIFFS");
  }

  WiFi.softAP("N.N.S_Quiz", "12345678");
  dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());

  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    if(isAuthorized) request->send(SPIFFS, "/index.html", "text/html");
    else request->send(200, "text/plain", "Please Scan RFID first!");
  });

  server.on("/start", HTTP_GET, [](AsyncWebServerRequest *request){
    studentCount++; 
    updateDisplay(); 
    tone(BUZZER_PIN, 1000, 200); 
    request->send(200);
  });
  // 1. مسار لاستلام الأسئلة من الدكتورة وحفظها
server.on("/save-quiz", HTTP_POST, [](AsyncWebServerRequest * request) {}, NULL, [](AsyncWebServerRequest * request, uint8_t *data, size_t len, size_t index, size_t total) {
    File file = SPIFFS.open("/quiz_data.json", FILE_WRITE);
    if (file) {
        file.write(data, len);
        file.close();
        request->send(200, "text/plain", "Quiz Saved on ESP32");
    } else {
        request->send(500, "text/plain", "Failed to save quiz");
    }
});

// 2. مسار عشان أي موبايل يطلب الأسئلة
server.on("/get-quiz", HTTP_GET, [](AsyncWebServerRequest *request){
    if (SPIFFS.exists("/quiz_data.json")) {
        request->send(SPIFFS, "/quiz_data.json", "application/json");
    } else {
        request->send(200, "application/json", "[]");
    }
});

  server.on("/win", HTTP_GET, [](AsyncWebServerRequest *request){
    tone(BUZZER_PIN, 1200, 150); 
    request->send(200, "text/plain", "Correct!");
  });

  server.on("/lose", HTTP_GET, [](AsyncWebServerRequest *request){
    tone(BUZZER_PIN, 400, 400); 
    request->send(200, "text/plain", "Wrong!");
  });

  // --- مسار التحذير: لما الموقع يبعت إن فاضل 30 ثانية ---
  // --- مسار التحذير: لما يوصل لـ 30 ثانية ---
  server.on("/warning", HTTP_GET, [](AsyncWebServerRequest *request){
    // الجملة دي معناها: "لو التحذير مش شغال فعلاً.. شغله وابدأ العد"
    if (!timerWarningActive) {
        timerWarningActive = true; 
        warningStartTime = millis(); // بنسجل اللحظة اللي بدأ فيها أول تحذير
        Serial.println("System: Global Warning Started!");
    }
    request->send(200, "text/plain", "Warning Sync Active");
});

  // --- مسار الإيقاف: لما الموقع يبعت إن الوقت خلص (صفر) ---
 // --- مسار الإيقاف: لما الوقت يخلص أو تدوسي Submit ---
  // --- مسار الإيقاف: لما الوقت يخلص أو تدوسي Submit ---
  server.on("/stop-warning", HTTP_GET, [](AsyncWebServerRequest *request){
    timerWarningActive = false; 
    noTone(BUZZER_PIN);               // اسكت يا بازر
    digitalWrite(RELAY_GREEN, LOW);   // اطفي يا خضراء
    digitalWrite(LED_RED, LOW);       // واطفي يا حمراء كمان (ده التعديل الجديد)
    request->send(200, "text/plain", "Warning Stopped - All Off");
  });
  server.on("/finish", HTTP_GET, [](AsyncWebServerRequest *request){
    if (request->hasParam("score") && request->hasParam("name")) {
        int score = request->getParam("score")->value().toInt();
        String name = request->getParam("name")->value();
        if (score >= highScore && score > 0) {
            highScore = score;
            topStudent = name;
        }
        updateDisplay(); 
    }
    request->send(200);
  });

  server.begin();
}

void loop() {
  dnsServer.processNextRequest();
  // --- 1. فحص كارت الـ RFID ---
  if (!rfidDisabled) { 
    if (rfid.PICC_IsNewCardPresent() && rfid.PICC_ReadCardSerial()) {
      isAuthorized = true; 
      rfidDisabled = true; 

      // صوت تنبيه الدخول
      tone(BUZZER_PIN, 3000); delay(100); noTone(BUZZER_PIN); delay(50);
      tone(BUZZER_PIN, 3000); delay(100); noTone(BUZZER_PIN); delay(50);
      tone(BUZZER_PIN, 4000); delay(150); noTone(BUZZER_PIN);

      // رسالة الترحيب
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Access Granted!");
      lcd.setCursor(0, 1);
      lcd.print("Let's goooo");

      // رعشة الدخول السريعة (3 ثواني)
      digitalWrite(LED_RED, LOW); 
      for (int i = 0; i < 15; i++) { 
        digitalWrite(LED_BLUE, HIGH); 
        delay(80); 
        digitalWrite(LED_BLUE, LOW); 
        delay(80); 
      }

      // العودة للحالة الطبيعية وعرض العداد
      digitalWrite(LED_BLUE, LOW); 
      digitalWrite(LED_RED,LOW); 
      updateDisplay(); 
    } 
  }

  // --- 2. تحذير الـ 30 ثانية (شغال طول ما المفتاح مفتوح من السيرفر) ---
  // --- 2. تحذير الـ 30 ثانية (النسخة اللي هتخلي اللمبة تنور غصب عنها) ---
  // --- 2. تحذير الـ 30 ثانية (تبادل اللمبة الحمراء والخضراء) ---
 // --- 2. تحذير الـ 30 ثانية الموحد (Global Warning) ---
  if (timerWarningActive) {
    // فحص: لو الوقت اللي فات من بداية التحذير عدى الـ 30 ثانية، اطفي كل حاجة
    if (millis() - warningStartTime >= warningDuration) {
      timerWarningActive = false;
      digitalWrite(RELAY_GREEN, LOW);
      digitalWrite(LED_RED, LOW);   // طفينا الاتنين مع بعض زي ما طلبتي
      noTone(BUZZER_PIN);
      Serial.println("Warning Finished Automatically.");
    } 
    else {
      // كود التبادل السريع (رعشة اللمبات)
      // الحالة الأولى: الخضراء تنور والحمراء تطفي
      digitalWrite(RELAY_GREEN, HIGH); 
      digitalWrite(LED_RED, LOW);
      tone(BUZZER_PIN, 500); 
      delay(100); 

      // الحالة الثانية: الخضراء تطفي والحمراء تنور
      digitalWrite(RELAY_GREEN, LOW); 
      digitalWrite(LED_RED, HIGH);
      noTone(BUZZER_PIN);
      delay(500); 
    }
  }
  
}