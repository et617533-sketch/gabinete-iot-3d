#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <SoftwareSerial.h>
#include <DHT.h>

// --- COMUNICACIÓN Y PANTALLA ---
SoftwareSerial espSerial(2, 3); // RX = D2 (desde ESP32 GPIO 17), TX = D3 (hacia ESP32 GPIO 16 con divisor)
LiquidCrystal_I2C lcd(0x27, 16, 2);

// --- PINES ASIGNADOS ---
#define STEP_PIN       4
#define DIR_PIN        5
#define FC_MIN_PIN     6
#define BTN_LUZ_PIN    7
#define BTN_MANT_PIN   8
#define BTN_EMERG_PIN  9
#define RELAY_FAN_PIN  10
#define RELAY_LED_PIN  11
#define DHTPIN         12
#define BTN_MODO_PIN   13

#define EN_PIN         A0 // Enable del A4988 (HIGH = apagado, LOW = encendido)
#define POT_TEMP_PIN   A1 // Potenciómetro temperatura
#define LED_EMERG_PIN  A2 // LED rojo parpadeante (Emergencia / Alerta Humo)
#define LED_MAINT_PIN  A3 // LED naranja alerta mantenimiento
// A4 (SDA) y A5 (SCL) reservados para LCD I2C
#define POT_HUM_PIN    A6 // Potenciómetro humedad
#define POT_HUMO_PIN   A7 // Potenciómetro MQ-2 / Sensor MQ-2 (0-5V -> 0-1000 ppm)

#define DHTTYPE        DHT11

// --- UMBRALES DINÁMICOS (MODIFICABLES DESDE EL GEMELO DIGITAL 3D) ---
float tempT1        = 28.0; // Apertura Nivel 1 (90°)
float tempT2        = 32.0; // Apertura Nivel 2 (180°)
int umbralHumoOn    = 450;  // Activa confinamiento hermético (0°)
int umbralHumoOff   = 420;  // Histéresis para liberar sin rebotes

DHT dht(DHTPIN, DHTTYPE);

// --- VARIABLES GLOBALES DE ESTADO ---
int posicionActual = 0;         // 0: 0°, 1: 90°, 2: 180°
int anguloActual = 0;           // Ángulo real reportado al Gemelo 3D (0-180)
float tempActual = 0.0;
float humActual = 0.0;
int humoPpm = 0;

bool fanState = false;
bool estadoLuz = false;
bool modoMantenimiento = false;
bool emergenciaActiva = false;
bool alertaHumo = false;
bool modoSensorReal = false;    // false = Potenciómetros, true = Sensor DHT11

// Estados previos para detección de pulsación y suelta
bool prevLecturaLuz = HIGH;
bool prevLecturaMant = HIGH;
bool prevLecturaEmerg = HIGH;
bool prevLecturaModo = LOW;     // D13 conectado a 5V

// Temporizadores no bloqueantes
unsigned long ultimoParpadeoMaint = 0;
bool estadoLedMaint = false;

unsigned long ultimoParpadeoEmerg = 0;
bool estadoLedEmerg = false;

unsigned long ultimoEnvioESP = 0;
const unsigned long intervaloTelemetria = 800; // ms
unsigned long ultimoTiempoSensor = 0;

// Antirrebote (debounce)
unsigned long ultimoDebounceLuz = 0;
unsigned long ultimoDebounceMant = 0;
unsigned long ultimoDebounceEmerg = 0;
unsigned long ultimoDebounceModo = 0;
const unsigned long tiempoDebounce = 50;

// --- DECLARACIONES ANTICIPADAS ---
void ejecutarHoming(bool mostrarMensaje = true);
void moverMotorGrados(int nivelObjetivo);
void enviarTelemetriaJSON();

int leerHumoPpm() {
  int raw = analogRead(POT_HUMO_PIN);
  return map(raw, 0, 1023, 0, 1000);
}

void actualizarParpadeoMaint() {
  if (millis() - ultimoParpadeoMaint >= 300) {
    ultimoParpadeoMaint = millis();
    estadoLedMaint = !estadoLedMaint;
    digitalWrite(LED_MAINT_PIN, estadoLedMaint ? HIGH : LOW);
  }
}

void actualizarParpadeoEmerg() {
  if (millis() - ultimoParpadeoEmerg >= 200) {
    ultimoParpadeoEmerg = millis();
    estadoLedEmerg = !estadoLedEmerg;
    digitalWrite(LED_EMERG_PIN, estadoLedEmerg ? HIGH : LOW);
  }
}

// Envía telemetría JSON compacta al ESP32
void enviarTelemetriaJSON() {
  bool enHome = (digitalRead(FC_MIN_PIN) == LOW);
  espSerial.print(F("{"t":"));
  espSerial.print(tempActual, 1);
  espSerial.print(F(","h":"));
  espSerial.print(humActual, 1);
  espSerial.print(F(","s":"));
  espSerial.print(humoPpm);
  espSerial.print(F(","p":"));
  espSerial.print(anguloActual);
  espSerial.print(F(","f":"));
  espSerial.print(fanState ? 1 : 0);
  espSerial.print(F(","l":"));
  espSerial.print(estadoLuz ? 1 : 0);
  espSerial.print(F(","home":"));
  espSerial.print(enHome ? 1 : 0);
  espSerial.print(F(","e":"));
  espSerial.print(emergenciaActiva ? 1 : 0);
  espSerial.print(F(","m":"));
  espSerial.print(modoMantenimiento ? 1 : 0);
  espSerial.print(F(","smoke":"));
  espSerial.print(alertaHumo ? 1 : 0);
  espSerial.print(F(","r":"));
  espSerial.print(modoSensorReal ? 1 : 0);
  espSerial.println(F("}"));
}

void actualizarTelemetriaPeriodica() {
  if (millis() - ultimoEnvioESP >= intervaloTelemetria) {
    ultimoEnvioESP = millis();
    enviarTelemetriaJSON();
  }
}

// --- ACCIONES CENTRALIZADAS ---
void activarEmergencia() {
  emergenciaActiva = true;
  digitalWrite(EN_PIN, HIGH);
  modoMantenimiento = false;
  fanState = false;
  estadoLuz = false;

  digitalWrite(LED_MAINT_PIN, LOW);
  digitalWrite(RELAY_FAN_PIN, LOW);
  digitalWrite(RELAY_LED_PIN, LOW);

  estadoLedEmerg = true;
  digitalWrite(LED_EMERG_PIN, HIGH);
  ultimoParpadeoEmerg = millis();

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(F("!! EMERGENCIA !!"));
  lcd.setCursor(0, 1);
  lcd.print(F("PULSE P/REARMAR"));

  enviarTelemetriaJSON();
}

void rearmarEmergencia() {
  emergenciaActiva = false;
  digitalWrite(LED_EMERG_PIN, LOW);
  estadoLedEmerg = false;
  digitalWrite(EN_PIN, LOW);
  delay(200);
  ejecutarHoming(true);
  ultimoTiempoSensor = 0;
  enviarTelemetriaJSON();
}

void alternarMantenimiento() {
  if (alertaHumo) return;

  modoMantenimiento = !modoMantenimiento;

  if (modoMantenimiento) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("MODO MANTENIM."));
    lcd.setCursor(0, 1);
    lcd.print(F("BUSCANDO HOME..."));

    fanState = false;
    digitalWrite(RELAY_FAN_PIN, LOW);
    ejecutarHoming(false);
  } else {
    digitalWrite(LED_MAINT_PIN, LOW);
    estadoLedMaint = false;
    fanState = false;
    digitalWrite(RELAY_FAN_PIN, LOW);
    ejecutarHoming(true);
    ultimoTiempoSensor = 0;
  }
  enviarTelemetriaJSON();
}

void aplicarNuevosUmbrales(float nt1, float nt2, int nmq) {
  if (nt1 >= 5.0 && nt2 > nt1 && nt2 <= 80.0) {
    tempT1 = nt1;
    tempT2 = nt2;
  }
  if (nmq >= 50 && nmq <= 1000) {
    umbralHumoOn = nmq;
    umbralHumoOff = max(30, nmq - 30);
  }

  Serial.print(F("[OK Umbrales] T1="));
  Serial.print(tempT1, 1);
  Serial.print(F(" T2="));
  Serial.print(tempT2, 1);
  Serial.print(F(" MQ2="));
  Serial.println(umbralHumoOn);

  if (!emergenciaActiva && !alertaHumo && !modoMantenimiento) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("Umbrales Act."));
    lcd.setCursor(0, 1);
    lcd.print(F("T1:"));
    lcd.print(tempT1, 0);
    lcd.print(F(" T2:"));
    lcd.print(tempT2, 0);
    lcd.print(F(" G:"));
    lcd.print(umbralHumoOn);
    delay(1500);
  }

  ultimoTiempoSensor = 0;
  enviarTelemetriaJSON();
}

// Detecta ciclo completo "pulsar y soltar" con antirrebote
bool pulsoYSuelta(uint8_t pin, bool &estadoEstable, bool &estadoPrevio, unsigned long &ultimoTiempo) {
  bool lecturaActual = digitalRead(pin);

  if (lecturaActual != estadoPrevio) {
    ultimoTiempo = millis();
    estadoPrevio = lecturaActual;
  }

  bool eventoCompletado = false;
  if ((millis() - ultimoTiempo) > tiempoDebounce) {
    if (estadoEstable == HIGH && lecturaActual == LOW) {
      estadoEstable = LOW;
    } else if (estadoEstable == LOW && lecturaActual == HIGH) {
      estadoEstable = HIGH;
      eventoCompletado = true;
    }
  }
  return eventoCompletado;
}

void verificarPulsadorModo() {
  static bool estableModo = LOW;
  bool lecturaActual = digitalRead(BTN_MODO_PIN);

  if (lecturaActual != prevLecturaModo) {
    ultimoDebounceModo = millis();
    prevLecturaModo = lecturaActual;
  }

  if ((millis() - ultimoDebounceModo) > tiempoDebounce) {
    if (estableModo == LOW && lecturaActual == HIGH) {
      estableModo = HIGH;
    } else if (estableModo == HIGH && lecturaActual == LOW) {
      estableModo = LOW;
      modoSensorReal = !modoSensorReal;
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print(modoSensorReal ? F("MODO: SENSOR") : F("MODO: POTENCIO."));
      enviarTelemetriaJSON();
      delay(800);
      ultimoTiempoSensor = 0;
    }
  }
}

void verificarPulsadorLuz() {
  static bool estableLuz = HIGH;
  if (pulsoYSuelta(BTN_LUZ_PIN, estableLuz, prevLecturaLuz, ultimoDebounceLuz)) {
    estadoLuz = !estadoLuz;
    digitalWrite(RELAY_LED_PIN, estadoLuz ? HIGH : LOW);
    enviarTelemetriaJSON();
  }
}

void verificarPulsadorMantenimiento() {
  static bool estableMant = HIGH;
  if (pulsoYSuelta(BTN_MANT_PIN, estableMant, prevLecturaMant, ultimoDebounceMant)) {
    alternarMantenimiento();
  }
}

void verificarPulsadorEmergencia() {
  static bool estableEmerg = HIGH;
  if (pulsoYSuelta(BTN_EMERG_PIN, estableEmerg, prevLecturaEmerg, ultimoDebounceEmerg)) {
    if (!emergenciaActiva) {
      activarEmergencia();
    } else {
      rearmarEmergencia();
    }
  }
}

void procesarLineaRemota(const char* linea) {
  Serial.print(F("[RX desde ESP32]: "));
  Serial.println(linea);

  if (linea[0] == 'S') {
    const char* p1 = linea + 1;
    const char* p2 = strchr(p1, ',');
    const char* p3 = p2 ? strchr(p2 + 1, ',') : NULL;
    if (p2 && p3) {
      aplicarNuevosUmbrales(atof(p1), atof(p2 + 1), atoi(p3 + 1));
    }
    return;
  }

  if (strstr(linea, "setpoints") != NULL) {
    const char* pt1 = strstr(linea, ""t1":");
    const char* pt2 = strstr(linea, ""t2":");
    const char* pmq = strstr(linea, ""mq2_max":");
    float nt1 = pt1 ? atof(pt1 + 5) : tempT1;
    float nt2 = pt2 ? atof(pt2 + 5) : tempT2;
    int nmq   = pmq ? atoi(pmq + 10) : umbralHumoOn;
    aplicarNuevosUmbrales(nt1, nt2, nmq);
  }
}

void verificarComandoESP32() {
  static char rxBuf[80];
  static uint8_t rxIdx = 0;
  static unsigned long lastRxMs = 0;

  if (rxIdx > 0 && (millis() - lastRxMs > 400)) {
    rxIdx = 0;
  }

  while (espSerial.available() > 0) {
    char cmd = espSerial.read();
    lastRxMs = millis();

    if (rxIdx > 0) {
      if (cmd == '
' || cmd == '') {
        rxBuf[rxIdx] = ' ';
        rxIdx = 0;
        if (!emergenciaActiva) procesarLineaRemota(rxBuf);
      } else if (rxIdx < sizeof(rxBuf) - 1) {
        rxBuf[rxIdx++] = cmd;
      } else {
        rxIdx = 0;
      }
      continue;
    }

    if (cmd == '
' || cmd == '' || cmd == ' ') continue;

    if (cmd == 'S' || cmd == '{') {
      rxBuf[0] = cmd;
      rxIdx = 1;
      continue;
    }

    if (cmd == 'E' && !emergenciaActiva) {
      activarEmergencia();
      return;
    } else if (cmd == 'R' && emergenciaActiva) {
      rearmarEmergencia();
      return;
    }

    if (emergenciaActiva) continue;

    if (cmd == '1') {
      estadoLuz = true;
      digitalWrite(RELAY_LED_PIN, HIGH);
      enviarTelemetriaJSON();
    } else if (cmd == '0') {
      estadoLuz = false;
      digitalWrite(RELAY_LED_PIN, LOW);
      enviarTelemetriaJSON();
    } else if (cmd == 'M') {
      alternarMantenimiento();
    } else if (cmd == 'H') {
      modoMantenimiento = false;
      digitalWrite(LED_MAINT_PIN, LOW);
      fanState = false;
      digitalWrite(RELAY_FAN_PIN, LOW);
      ejecutarHoming(true);
      ultimoTiempoSensor = 0;
      enviarTelemetriaJSON();
    }
  }
}

void verificarConfinamientoHumo() {
  humoPpm = leerHumoPpm();

  if (!alertaHumo && humoPpm >= umbralHumoOn) {
    alertaHumo = true;
    modoMantenimiento = false;
    digitalWrite(LED_MAINT_PIN, LOW);

    fanState = false;
    digitalWrite(RELAY_FAN_PIN, LOW);

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("!! ALERTA HUMO !!"));
    lcd.setCursor(0, 1);
    lcd.print(F("CONFINANDO A 0d"));

    ejecutarHoming(false);
    enviarTelemetriaJSON();
  } else if (alertaHumo && humoPpm <= umbralHumoOff) {
    alertaHumo = false;
    digitalWrite(LED_EMERG_PIN, LOW);
    estadoLedEmerg = false;
    ultimoTiempoSensor = 0;
    enviarTelemetriaJSON();
  }
}

void esperaActiva(unsigned long ms) {
  unsigned long inicio = millis();
  while (millis() - inicio < ms) {
    verificarPulsadorEmergencia();
    verificarComandoESP32();
    if (emergenciaActiva) return;

    verificarConfinamientoHumo();
    if (alertaHumo) return;

    verificarPulsadorMantenimiento();
    if (!modoMantenimiento) return;

    verificarPulsadorLuz();
    actualizarParpadeoMaint();
    actualizarTelemetriaPeriodica();
  }
}

void darPasos(int pasos, bool direccion, int retardoMicroseg) {
  digitalWrite(DIR_PIN, direccion ? HIGH : LOW);
  for (int x = 0; x < pasos; x++) {
    verificarPulsadorEmergencia();
    if (emergenciaActiva) return;

    if (!direccion && digitalRead(FC_MIN_PIN) == LOW) {
      posicionActual = 0;
      anguloActual = 0;
      return;
    }

    digitalWrite(STEP_PIN, HIGH);
    delayMicroseconds(retardoMicroseg);
    digitalWrite(STEP_PIN, LOW);
    delayMicroseconds(retardoMicroseg);

    if (x % 5 == 0) {
      verificarPulsadorMantenimiento();
      verificarPulsadorLuz();
      verificarComandoESP32();
      if (modoMantenimiento) {
        actualizarParpadeoMaint();
      }
    }
  }
}

void ejecutarHoming(bool mostrarMensaje) {
  if (digitalRead(FC_MIN_PIN) == LOW) {
    posicionActual = 0;
    anguloActual = 0;
    return;
  }

  digitalWrite(DIR_PIN, LOW);
  delay(10);

  if (mostrarMensaje) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("Calibrando..."));
    lcd.setCursor(0, 1);
    lcd.print(F("Buscando Homing"));
  }

  while (digitalRead(FC_MIN_PIN) == HIGH) {
    verificarPulsadorEmergencia();
    verificarComandoESP32();
    if (emergenciaActiva) return;

    digitalWrite(STEP_PIN, HIGH);
    delayMicroseconds(2000);
    digitalWrite(STEP_PIN, LOW);
    delayMicroseconds(2000);

    verificarPulsadorLuz();
    if (modoMantenimiento) {
      actualizarParpadeoMaint();
    }
  }
  posicionActual = 0;
  anguloActual = 0;
}

void moverMotorGrados(int nivelObjetivo) {
  if (emergenciaActiva) return;

  if (nivelObjetivo != posicionActual) {
    if (nivelObjetivo > posicionActual) {
      int pasos = (nivelObjetivo - posicionActual) * 50;
      darPasos(pasos, true, 2000);
    } else {
      int pasos = (posicionActual - nivelObjetivo) * 50;
      darPasos(pasos, false, 2000);
    }
    if (!emergenciaActiva) {
      posicionActual = nivelObjetivo;
      anguloActual = posicionActual * 90;
    }
  }
}

void ejecutarModoMantenimiento() {
  const int velocidadCorrido = 7000;
  actualizarParpadeoMaint();

  lcd.setCursor(0, 1);
  lcd.print(F("SALTOS 10 PASOS "));

  fanState = true;
  digitalWrite(RELAY_FAN_PIN, HIGH);
  enviarTelemetriaJSON();

  for (int i = 1; i <= 10; i++) {
    if (!modoMantenimiento || emergenciaActiva || alertaHumo) return;
    darPasos(10, true, 2000);
    if (!modoMantenimiento || emergenciaActiva || alertaHumo) return;
    anguloActual = i * 18;
    esperaActiva(500);
  }
  esperaActiva(1000);

  for (int i = 1; i <= 10; i++) {
    if (!modoMantenimiento || emergenciaActiva || alertaHumo) return;
    darPasos(10, false, 2000);
    if (!modoMantenimiento || emergenciaActiva || alertaHumo) return;

    if (i == 10 || digitalRead(FC_MIN_PIN) == LOW) {
      posicionActual = 0;
      anguloActual = 0;
      fanState = false;
      digitalWrite(RELAY_FAN_PIN, LOW);
      enviarTelemetriaJSON();
      break;
    } else {
      anguloActual = (10 - i) * 18;
      esperaActiva(500);
    }
  }

  fanState = false;
  digitalWrite(RELAY_FAN_PIN, LOW);
  esperaActiva(1000);
  if (!modoMantenimiento || emergenciaActiva || alertaHumo) return;

  lcd.setCursor(0, 1);
  lcd.print(F("BARRIDO CORRIDO "));

  fanState = true;
  digitalWrite(RELAY_FAN_PIN, HIGH);
  enviarTelemetriaJSON();

  for (int i = 1; i <= 10; i++) {
    if (!modoMantenimiento || emergenciaActiva || alertaHumo) return;
    darPasos(10, true, velocidadCorrido);
    verificarConfinamientoHumo();
    if (!modoMantenimiento || emergenciaActiva || alertaHumo) return;
    anguloActual = i * 18;
  }
  enviarTelemetriaJSON();
  esperaActiva(1000);

  for (int i = 1; i <= 10; i++) {
    if (!modoMantenimiento || emergenciaActiva || alertaHumo) return;
    darPasos(10, false, velocidadCorrido);
    verificarConfinamientoHumo();
    if (!modoMantenimiento || emergenciaActiva || alertaHumo) return;

    if (i == 10 || digitalRead(FC_MIN_PIN) == LOW) {
      posicionActual = 0;
      anguloActual = 0;
      fanState = false;
      digitalWrite(RELAY_FAN_PIN, LOW);
      enviarTelemetriaJSON();
      break;
    } else {
      anguloActual = (10 - i) * 18;
    }
  }

  fanState = false;
  digitalWrite(RELAY_FAN_PIN, LOW);
  esperaActiva(1000);
}

void setup() {
  pinMode(EN_PIN, OUTPUT);
  digitalWrite(EN_PIN, HIGH);

  pinMode(STEP_PIN, OUTPUT);
  pinMode(DIR_PIN, OUTPUT);
  digitalWrite(STEP_PIN, LOW);
  digitalWrite(DIR_PIN, LOW);

  pinMode(FC_MIN_PIN, INPUT_PULLUP);

  Serial.begin(115200);
  espSerial.begin(9600);

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print(F("Sistema Termico"));
  lcd.setCursor(0, 1);
  lcd.print(F("Iniciando Homing"));

  dht.begin();

  pinMode(RELAY_FAN_PIN, OUTPUT);
  pinMode(RELAY_LED_PIN, OUTPUT);
  pinMode(LED_MAINT_PIN, OUTPUT);
  pinMode(LED_EMERG_PIN, OUTPUT);

  pinMode(BTN_LUZ_PIN, INPUT_PULLUP);
  pinMode(BTN_MANT_PIN, INPUT_PULLUP);
  pinMode(BTN_EMERG_PIN, INPUT_PULLUP);
  pinMode(BTN_MODO_PIN, INPUT);

  digitalWrite(RELAY_FAN_PIN, LOW);
  digitalWrite(RELAY_LED_PIN, LOW);
  digitalWrite(LED_MAINT_PIN, LOW);
  digitalWrite(LED_EMERG_PIN, LOW);

  digitalWrite(EN_PIN, LOW);
  delay(10);
  ejecutarHoming(true);
  enviarTelemetriaJSON();
}

void loop() {
  verificarPulsadorEmergencia();
  verificarComandoESP32();

  if (emergenciaActiva) {
    actualizarParpadeoEmerg();
    digitalWrite(RELAY_FAN_PIN, LOW);
    digitalWrite(RELAY_LED_PIN, LOW);
    actualizarTelemetriaPeriodica();
    return;
  }

  verificarConfinamientoHumo();

  if (alertaHumo) {
    actualizarParpadeoEmerg();
    fanState = false;
    digitalWrite(RELAY_FAN_PIN, LOW);
    verificarPulsadorLuz();

    static unsigned long ultimoLcdHumo = 0;
    if (millis() - ultimoLcdHumo >= 1000) {
      ultimoLcdHumo = millis();
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print(F("!! HUMO:"));
      lcd.print(humoPpm);
      lcd.print(F("ppm"));
      lcd.setCursor(0, 1);
      lcd.print(F("SELLADO 0d FAN:0"));
    }

    actualizarTelemetriaPeriodica();
    return;
  }

  digitalWrite(LED_EMERG_PIN, LOW);
  verificarPulsadorMantenimiento();
  verificarPulsadorModo();
  verificarPulsadorLuz();

  if (modoMantenimiento) {
    ejecutarModoMantenimiento();
    return;
  }

  digitalWrite(LED_MAINT_PIN, LOW);

  if (ultimoTiempoSensor == 0 || (millis() - ultimoTiempoSensor >= 1500)) {
    ultimoTiempoSensor = millis();

    if (modoSensorReal) {
      float t = dht.readTemperature();
      float h = dht.readHumidity();
      if (!isnan(t) && !isnan(h)) {
        tempActual = t;
        humActual = h;
      }
    } else {
      int valorPotTemp = analogRead(POT_TEMP_PIN);
      tempActual = map(valorPotTemp, 0, 1023, 0, 500) / 10.0;
      int valorPotHum = analogRead(POT_HUM_PIN);
      humActual = map(valorPotHum, 0, 1023, 200, 900) / 10.0;
    }

    humoPpm = leerHumoPpm();

    if (humoPpm >= umbralHumoOn) {
      return;
    }

    // CONTROL TÉRMICO CON UMBRALES DINÁMICOS (tempT1 y tempT2)
    int posicionObjetivo = 0;

    if (tempActual > tempT2) {
      posicionObjetivo = 2; // 180°
      fanState = true;
    } else if (tempActual >= tempT1) {
      posicionObjetivo = 1; // 90°
      fanState = true;
    } else {
      posicionObjetivo = 0; // 0°
      fanState = false;
    }

    moverMotorGrados(posicionObjetivo);
    if (emergenciaActiva) return;

    digitalWrite(RELAY_FAN_PIN, fanState ? HIGH : LOW);

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("T:"));
    lcd.print(tempActual, 1);
    lcd.print((char)223);
    lcd.print(F("C S:"));
    lcd.print(humoPpm);
    lcd.setCursor(15, 0);
    lcd.print(modoSensorReal ? 'R' : 'S');

    lcd.setCursor(0, 1);
    lcd.print(F("P:"));
    lcd.print(anguloActual);
    lcd.print(F("d H:"));
    lcd.print((int)humActual);
    lcd.print(F("% "));
    lcd.print(estadoLuz ? F("L1") : F("L0"));

    enviarTelemetriaJSON();
    ultimoEnvioESP = millis();
  }
}
