/* =============================================================================
 *  Monitoramento de Saúde em Tempo Real – firmware do ESP32-DevKitC
 *  Autor: Gustavo Soares da Cunha – Universidade Presbiteriana Mackenzie, 2026
 *
 *  Sensores : MAX30101 (frequência cardíaca e SpO2) e MLX90614 (temperatura),
 *             ambos no barramento I2C (GPIO 21 = SDA, GPIO 22 = SCL).
 *  Atuadores: buzzer piezoelétrico passivo (GPIO 25, PWM) e LED (GPIO 26).
 *  Internet : Wi-Fi + MQTT (biblioteca PubSubClient).
 *
 *  Tópicos MQTT (TOPICO_BASE definido em config.h):
 *    <base>/sinais   ESP32 -> broker  JSON periódico (a cada 5 s)
 *    <base>/alerta   ESP32 -> broker  início/fim de alerta
 *    <base>/status   ESP32 -> broker  "online" / "offline" (LWT, retido)
 *    <base>/comando  broker -> ESP32  "silenciar" | "acionar" | "parar"
 *                                     e, para medir tempos de resposta:
 *                                     "teste_buzzer" | "teste_led" | "medir"
 *    <base>/ack      ESP32 -> broker  confirmação de comando com horário da ação
 *    <base>/medicao  ESP32 -> broker  leitura sob demanda com horário da leitura
 *
 *  Bibliotecas (Gerenciador de Bibliotecas da Arduino IDE):
 *    - SparkFun MAX3010x Pulse and Proximity Sensor Library
 *    - Adafruit MLX90614 Library
 *    - PubSubClient (Nick O'Leary)
 *    - ArduinoJson (Benoit Blanchon), versão 7
 * ========================================================================== */

#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include <sys/time.h>
#include "MAX30105.h"          // a classe MAX30105 também atende MAX30101/MAX30102
#include "heartRate.h"         // checkForBeat(): detecção de batimentos
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"   // aviso interno da biblioteca
#include "spo2_algorithm.h"    // algoritmo de SpO2 da Maxim
#pragma GCC diagnostic pop
#include <Adafruit_MLX90614.h>

#include "config.h"            // copie config.example.h para config.h

#ifndef SIMULACAO_POT
#define SIMULACAO_POT 0
#endif
const int POT_FC = 34, POT_TEMP = 35, POT_SPO2 = 32;   // usados só no modo de simulação
float potFC(); float potTemp(); float potSpO2();

// ----------------------------------------------------------------- pinos
const int PINO_SDA    = 21;
const int PINO_SCL    = 22;
const int PINO_BUZZER = 25;
const int PINO_LED    = 26;
const int FREQ_BUZZER = 2000;  // Hz

// ----------------------------------------------------------------- tempos (ms)
const uint32_t INTERVALO_PUBLICACAO = 5000;
const uint32_t INTERVALO_TEMP       = 1000;
const uint32_t INTERVALO_ALERTA     = 1000;
const uint32_t INTERVALO_RECONEXAO  = 5000;
const uint32_t TEMPO_SILENCIO       = 5UL * 60UL * 1000UL;  // 5 min
const uint8_t  SEGUNDOS_CONFIRMACAO = 10;                   // fora da faixa por 10 s

// ----------------------------------------------------------------- tópicos
const char* T_SINAIS  = TOPICO_BASE "/sinais";
const char* T_ALERTA  = TOPICO_BASE "/alerta";
const char* T_STATUS  = TOPICO_BASE "/status";
const char* T_COMANDO = TOPICO_BASE "/comando";
const char* T_ACK     = TOPICO_BASE "/ack";
const char* T_MEDICAO = TOPICO_BASE "/medicao";

// ----------------------------------------------------------------- objetos
MAX30105 sensorOptico;
Adafruit_MLX90614 termometro;
#if MQTT_USAR_TLS
WiFiClientSecure clienteRede;
#else
WiFiClient clienteRede;
#endif
PubSubClient mqtt(clienteRede);

// ----------------------------------------------------------------- estado dos sensores
bool maxOk = false, mlxOk = false;
bool dedoPresente = false;

// frequência cardíaca (média móvel dos últimos 4 batimentos)
const uint8_t N_BATIMENTOS = 4;
float batimentos[N_BATIMENTOS];
uint8_t idxBat = 0, qtdBat = 0;
uint32_t ultimoBatimento = 0;
float fcMedia = 0;

// SpO2 (buffer de 100 amostras a 25 amostras/s = 4 s)
const int32_t TAM_BUFFER = 100;
uint32_t bufIR[TAM_BUFFER], bufVermelho[TAM_BUFFER];
int32_t posBuffer = 0;
int32_t spo2 = 0;
int8_t spo2Valido = 0;

// temperatura (média das últimas 5 leituras)
const uint8_t N_TEMP = 5;
float temps[N_TEMP];
uint8_t idxTemp = 0, qtdTemp = 0;
float tempMedia = NAN;

// valores simulados (para testar alertas pelo Monitor Serial)
float simFC = NAN, simSpO2 = NAN, simTemp = NAN;

// ----------------------------------------------------------------- estado do alerta
uint8_t contFora[3] = {0, 0, 0};   // 0 = FC, 1 = SpO2, 2 = temperatura
uint8_t contNormal = 0;
bool alertaAtivo = false;
const char* sinalAlerta = "";
float valorAlerta = 0;
uint32_t silencioAte = 0;
bool acionamentoRemoto = false;
uint32_t testeBuzzerAte = 0, testeLedAte = 0;   // pulsos de teste (medição de latência)

// ----------------------------------------------------------------- temporizadores
uint32_t tPublicacao = 0, tTemp = 0, tAlerta = 0, tReconexao = 0, tBuzzer = 0, tLed = 0;
bool estadoBuzzer = false, estadoLed = false;
bool relogioOk = false;

// ============================================================================
//  Utilidades
// ============================================================================

// Horário atual em milissegundos desde 1970 (UTC), sincronizado por NTP.
uint64_t agoraMs() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return (uint64_t)tv.tv_sec * 1000ULL + tv.tv_usec / 1000ULL;
}

void buzzerInicia() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PINO_BUZZER, FREQ_BUZZER, 8);
#else
  ledcSetup(0, FREQ_BUZZER, 8);
  ledcAttachPin(PINO_BUZZER, 0);
#endif
}

void buzzerTom(bool ligado) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PINO_BUZZER, ligado ? FREQ_BUZZER : 0);
#else
  ledcWriteTone(0, ligado ? FREQ_BUZZER : 0);
#endif
}

// Valores efetivos (simulados têm prioridade sobre os medidos)
bool fcValida()   { return !isnan(simFC)   || (dedoPresente && qtdBat >= N_BATIMENTOS); }
bool spo2Valida() { return !isnan(simSpO2) || (dedoPresente && spo2Valido == 1); }
bool tempValida() { return !isnan(simTemp) || !isnan(tempMedia); }
float valorFC()   { return !isnan(simFC)   ? simFC   : fcMedia; }
float valorSpO2() { return !isnan(simSpO2) ? simSpO2 : (float)spo2; }
float valorTemp() { return !isnan(simTemp) ? simTemp : tempMedia; }

// ============================================================================
//  Conectividade
// ============================================================================

void conectaWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_SENHA);
  Serial.printf("[WiFi] Conectando a %s", WIFI_SSID);
  uint32_t inicio = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - inicio < 15000) {
    delay(250);
    Serial.print(".");
  }
  Serial.println(WiFi.status() == WL_CONNECTED ? " ok" : " falhou (tentará de novo)");
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("[WiFi] IP: %s\n", WiFi.localIP().toString().c_str());
  }
  configTime(0, 0, "pool.ntp.org", "a.st1.ntp.br");  // relógio em UTC
}

bool conectaMQTT() {
  char idCliente[40];
  snprintf(idCliente, sizeof(idCliente), "esp32-saude-%06llX", ESP.getEfuseMac() & 0xFFFFFF);
  Serial.printf("[MQTT] Conectando a %s:%d como %s... ", MQTT_HOST, MQTT_PORTA, idCliente);

  const char* usuario = strlen(MQTT_USUARIO) ? MQTT_USUARIO : nullptr;
  const char* senha   = strlen(MQTT_SENHA)   ? MQTT_SENHA   : nullptr;
  // Last Will and Testament: o broker publica "offline" (retido) se o ESP32 cair.
  bool ok = mqtt.connect(idCliente, usuario, senha, T_STATUS, 1, true, "offline");
  if (!ok) {
    Serial.printf("falhou, estado=%d\n", mqtt.state());
    return false;
  }
  Serial.println("ok");
  mqtt.publish(T_STATUS, "online", true);
  mqtt.subscribe(T_COMANDO, 1);
  return true;
}

void mantemConexao() {
  if (mqtt.connected()) {
    mqtt.loop();
    return;
  }
  if (millis() - tReconexao >= INTERVALO_RECONEXAO) {
    tReconexao = millis();
    if (WiFi.status() == WL_CONNECTED) conectaMQTT();
    else Serial.println("[WiFi] Sem conexão, aguardando reconexão automática");
  }
}

// ============================================================================
//  Comandos recebidos via MQTT
// ============================================================================

void publicaAck(const char* acao, const char* id, uint64_t t0) {
  JsonDocument doc;
  doc["acao"] = acao;
  if (id && id[0]) doc["id"] = id;
  if (t0) doc["t0"] = t0;            // carimbo enviado pelo painel
  doc["t_acao"] = agoraMs();          // momento em que o atuador foi acionado
  char buf[160];
  serializeJson(doc, buf);
  mqtt.publish(T_ACK, buf);
}

// Leitura imediata de um sensor, publicada com o horário exato da leitura.
// Usada para medir o tempo entre a detecção do sensor e a chegada ao painel.
void publicaMedicao(const char* sensor, const char* id, uint64_t t0) {
  JsonDocument doc;
  doc["sensor"] = sensor;
  if (strcmp(sensor, "mlx90614") == 0) {
    if (mlxOk)              doc["valor"] = round((termometro.readObjectTempC() + TEMP_OFFSET) * 10) / 10.0;
    else if (SIMULACAO_POT) doc["valor"] = round(potTemp() * 10) / 10.0;
    else return;
  } else {
    if (maxOk)              doc["valor"] = sensorOptico.getIR();   // amostra IR mais recente
    else if (SIMULACAO_POT) doc["valor"] = (int)round(potFC());
    else return;
  }
  doc["t_leitura"] = agoraMs();
  if (id && id[0]) doc["id"] = id;
  if (t0) doc["t0"] = t0;
  char buf[180];
  serializeJson(doc, buf);
  mqtt.publish(T_MEDICAO, buf);
}

// Aceita texto simples ("silenciar") ou JSON {"acao":"silenciar","id":"7","t0":1762...}
void aoReceberMensagem(char* topico, byte* payload, unsigned int tam) {
  char texto[200];
  tam = min(tam, (unsigned int)sizeof(texto) - 1);
  memcpy(texto, payload, tam);
  texto[tam] = '\0';

  char acao[20] = "";
  char id[24] = "";
  char sensor[12] = "max30101";
  uint64_t t0 = 0;

  if (texto[0] == '{') {
    JsonDocument doc;
    if (deserializeJson(doc, texto) == DeserializationError::Ok) {
      strlcpy(acao, doc["acao"] | "", sizeof(acao));
      strlcpy(id, doc["id"] | "", sizeof(id));
      t0 = doc["t0"] | (uint64_t)0;
      strlcpy(sensor, doc["sensor"] | "max30101", sizeof(sensor));
    }
  } else {
    strlcpy(acao, texto, sizeof(acao));
  }

  Serial.printf("[MQTT] Comando recebido: %s\n", acao);

  if (strcmp(acao, "silenciar") == 0) {
    silencioAte = millis() + TEMPO_SILENCIO;
    acionamentoRemoto = false;
    buzzerTom(false); estadoBuzzer = false;
  } else if (strcmp(acao, "acionar") == 0) {
    acionamentoRemoto = true;
    estadoBuzzer = true; buzzerTom(true); tBuzzer = millis();   // ação imediata
  } else if (strcmp(acao, "parar") == 0) {
    acionamentoRemoto = false;
    buzzerTom(false); estadoBuzzer = false;
  } else if (strcmp(acao, "teste_buzzer") == 0) {
    testeBuzzerAte = millis() + 500;            // um bipe de 0,5 s
    estadoBuzzer = true; buzzerTom(true);
  } else if (strcmp(acao, "teste_led") == 0) {
    testeLedAte = millis() + 1000;              // LED aceso por 1 s
    digitalWrite(PINO_LED, HIGH);
  } else if (strcmp(acao, "medir") == 0) {
    publicaMedicao(sensor, id, t0);
    return;
  } else {
    return;  // comando desconhecido: ignorado
  }
  publicaAck(acao, id, t0);
}

// ============================================================================
//  Leitura dos sensores
// ============================================================================

void zeraOptico() {
  qtdBat = 0; idxBat = 0; fcMedia = 0;
  posBuffer = 0; spo2Valido = 0;
}

void leSensorOptico() {
  if (!maxOk) return;
  sensorOptico.check();                       // copia o FIFO do sensor
  while (sensorOptico.available()) {
    uint32_t vermelho = sensorOptico.getFIFORed();
    uint32_t ir       = sensorOptico.getFIFOIR();
    sensorOptico.nextSample();

    bool dedo = ir >= LIMIAR_DEDO;
    if (dedo != dedoPresente) {
      dedoPresente = dedo;
      Serial.println(dedo ? "[MAX30101] Dedo detectado" : "[MAX30101] Sem dedo");
      zeraOptico();
    }
    if (!dedoPresente) continue;

    // Frequência cardíaca: intervalo entre picos do sinal IR
    if (checkForBeat(ir)) {
      uint32_t agora = millis();
      uint32_t delta = agora - ultimoBatimento;
      ultimoBatimento = agora;
      float bpm = 60000.0f / delta;
      if (bpm > 30 && bpm < 220) {
        batimentos[idxBat] = bpm;
        idxBat = (idxBat + 1) % N_BATIMENTOS;
        if (qtdBat < N_BATIMENTOS) qtdBat++;
        float soma = 0;
        for (uint8_t i = 0; i < qtdBat; i++) soma += batimentos[i];
        fcMedia = soma / qtdBat;
      }
    }

    // SpO2: a cada 100 amostras (4 s), aplica o algoritmo da Maxim
    bufIR[posBuffer] = ir;
    bufVermelho[posBuffer] = vermelho;
    if (++posBuffer >= TAM_BUFFER) {
      int32_t fcAlg; int8_t fcAlgValida;
      maxim_heart_rate_and_oxygen_saturation(bufIR, TAM_BUFFER, bufVermelho,
                                             &spo2, &spo2Valido, &fcAlg, &fcAlgValida);
      if (spo2 > 100) spo2Valido = 0;
      posBuffer = 0;
    }
  }
}

void leTemperatura() {
  if (!mlxOk || millis() - tTemp < INTERVALO_TEMP) return;
  tTemp = millis();
  double t = termometro.readObjectTempC();
  if (isnan(t) || t < 0 || t > 60) return;      // descarta leituras absurdas
  temps[idxTemp] = (float)t + TEMP_OFFSET;
  idxTemp = (idxTemp + 1) % N_TEMP;
  if (qtdTemp < N_TEMP) qtdTemp++;
  float soma = 0;
  for (uint8_t i = 0; i < qtdTemp; i++) soma += temps[i];
  tempMedia = soma / qtdTemp;
}

// ============================================================================
//  Modo de simulação: potenciômetros no lugar dos sensores ausentes (Wokwi)
// ============================================================================

float potFC()   { return 40.0f + analogRead(POT_FC)   * 120.0f / 4095.0f; }
float potTemp() { return 35.0f + analogRead(POT_TEMP) *   5.0f / 4095.0f; }
float potSpO2() { return 80.0f + analogRead(POT_SPO2) *  20.0f / 4095.0f; }

void leSimulacao() {
#if SIMULACAO_POT
  static uint32_t t = 0;
  if (millis() - t < 1000) return;
  t = millis();
  if (!maxOk) {
    dedoPresente = true;
    fcMedia = potFC(); qtdBat = N_BATIMENTOS;
    spo2 = (int32_t)round(potSpO2()); spo2Valido = 1;
  }
  if (!mlxOk) tempMedia = potTemp();
#endif
}

// ============================================================================
//  Publicação dos sinais
// ============================================================================

void publicaSinais() {
  if (millis() - tPublicacao < INTERVALO_PUBLICACAO) return;
  tPublicacao = millis();

  JsonDocument doc;
  if (fcValida())   doc["bpm"]  = (int)round(valorFC());   else doc["bpm"]  = nullptr;
  if (spo2Valida()) doc["spo2"] = (int)round(valorSpO2()); else doc["spo2"] = nullptr;
  if (tempValida()) doc["temp"] = round(valorTemp() * 10) / 10.0; else doc["temp"] = nullptr;
  doc["valido"] = fcValida() && spo2Valida();
  doc["dedo"]   = dedoPresente;
  doc["alerta"] = alertaAtivo;
  doc["ts"]     = agoraMs();                 // momento da leitura (medição de latência)

  char buf[200];
  serializeJson(doc, buf);
  Serial.printf("[Sinais] %s\n", buf);
  if (mqtt.connected()) mqtt.publish(T_SINAIS, buf);
}

// ============================================================================
//  Lógica de alerta
// ============================================================================

void publicaAlerta(const char* evento) {
  JsonDocument doc;
  doc["evento"] = evento;                    // "inicio" ou "fim"
  doc["sinal"]  = sinalAlerta;
  doc["valor"]  = valorAlerta;
  doc["ts"]     = agoraMs();
  char buf[160];
  serializeJson(doc, buf);
  Serial.printf("[Alerta] %s\n", buf);
  if (mqtt.connected()) mqtt.publish(T_ALERTA, buf);
}

void avaliaAlerta() {
  if (millis() - tAlerta < INTERVALO_ALERTA) return;
  tAlerta = millis();

  bool fora[3] = {
    fcValida()   && (valorFC() < FC_MIN || valorFC() > FC_MAX),
    spo2Valida() && valorSpO2() < SPO2_MIN,
    tempValida() && valorTemp() >= TEMP_MAX
  };
  const char* nomes[3] = {"frequencia_cardiaca", "spo2", "temperatura"};
  float valores[3] = {valorFC(), valorSpO2(), valorTemp()};

  bool algumFora = false;
  for (int i = 0; i < 3; i++) {
    contFora[i] = fora[i] ? min(contFora[i] + 1, 255) : 0;
    if (fora[i]) algumFora = true;
  }
  contNormal = algumFora ? 0 : min(contNormal + 1, 255);

  if (!alertaAtivo) {
    for (int i = 0; i < 3; i++) {
      if (contFora[i] >= SEGUNDOS_CONFIRMACAO) {
        alertaAtivo = true;
        sinalAlerta = nomes[i];
        valorAlerta = valores[i];
        silencioAte = 0;
        tBuzzer = 0;
        publicaAlerta("inicio");
        break;
      }
    }
  } else if (contNormal >= SEGUNDOS_CONFIRMACAO) {
    alertaAtivo = false;
    valorAlerta = 0;
    publicaAlerta("fim");
    sinalAlerta = "";
  }
}

// ============================================================================
//  Atuadores (Tabela 3 do artigo)
// ============================================================================

void atualizaAtuadores() {
  uint32_t agora = millis();
  bool silenciado = silencioAte && (int32_t)(silencioAte - agora) > 0;
  bool buzzerDeveTocar = acionamentoRemoto || (alertaAtivo && !silenciado);
  bool testeBuzzer = testeBuzzerAte && (int32_t)(testeBuzzerAte - agora) > 0;
  bool testeLed    = testeLedAte    && (int32_t)(testeLedAte    - agora) > 0;

  // Buzzer: bipes de 2 kHz, alternando a cada 0,5 s
  if (testeBuzzer) {
    // pulso de teste em andamento: mantém o tom ligado
  } else if (buzzerDeveTocar) {
    if (agora - tBuzzer >= 500) {
      tBuzzer = agora;
      estadoBuzzer = !estadoBuzzer;
      buzzerTom(estadoBuzzer);
    }
  } else if (estadoBuzzer) {
    estadoBuzzer = false;
    buzzerTom(false);
  }

  // LED: pisca 2x/s em alerta ou acionamento; aceso sem broker; apagado no normal
  if (testeLed) {
    digitalWrite(PINO_LED, HIGH);
  } else if (alertaAtivo || acionamentoRemoto) {
    if (agora - tLed >= 250) {
      tLed = agora;
      estadoLed = !estadoLed;
      digitalWrite(PINO_LED, estadoLed);
    }
  } else {
    estadoLed = !mqtt.connected();
    digitalWrite(PINO_LED, estadoLed);
  }
}

// ============================================================================
//  Comandos pelo Monitor Serial (testes sem alterar sinais vitais reais)
//    sim fc 135   |  sim spo2 88  |  sim temp 38.2  |  sim off
// ============================================================================

void leSerial() {
  static char linha[40];
  static uint8_t pos = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      linha[pos] = '\0';
      pos = 0;
      char tipo[8]; float valor;
      if (strcmp(linha, "sim off") == 0) {
        simFC = simSpO2 = simTemp = NAN;
        Serial.println("[Sim] Simulação desligada");
      } else if (sscanf(linha, "sim %7s %f", tipo, &valor) == 2) {
        if (strcmp(tipo, "fc") == 0) simFC = valor;
        else if (strcmp(tipo, "spo2") == 0) simSpO2 = valor;
        else if (strcmp(tipo, "temp") == 0) simTemp = valor;
        Serial.printf("[Sim] %s = %.1f\n", tipo, valor);
      }
    } else if (pos < sizeof(linha) - 1) {
      linha[pos++] = c;
    }
  }
}

// ============================================================================
//  setup / loop
// ============================================================================

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== Monitoramento de Saude IoT - ESP32 ===");

  pinMode(PINO_LED, OUTPUT);
  digitalWrite(PINO_LED, HIGH);              // aceso até conectar ao broker
  buzzerInicia();
  buzzerTom(false);

  // Barramento I2C compartilhado a 100 kHz (aceito pelos dois sensores)
  Wire.begin(PINO_SDA, PINO_SCL);
  Wire.setClock(100000);

  maxOk = sensorOptico.begin(Wire, I2C_SPEED_STANDARD);
  if (maxOk) {
    // brilho 60, média de 4 amostras, modo vermelho+IR, 100 amostras/s,
    // largura de pulso 411 us, faixa do ADC 4096 -> 25 amostras/s efetivas
    sensorOptico.setup(60, 4, 2, 100, 411, 4096);
    Serial.println("[MAX30101] ok (0x57)");
  } else {
    Serial.println("[MAX30101] NAO encontrado - confira as ligacoes");
  }

  mlxOk = termometro.begin();
#if SIMULACAO_POT
  pinMode(POT_FC, INPUT); pinMode(POT_TEMP, INPUT); pinMode(POT_SPO2, INPUT);
  if (!maxOk || !mlxOk) Serial.println("[SIM] Sensor ausente: usando potenciometros (GPIO 34/35/32)");
#endif
  Serial.println(mlxOk ? "[MLX90614] ok (0x5A)" : "[MLX90614] NAO encontrado - confira as ligacoes");

  conectaWiFi();

#if MQTT_USAR_TLS
  // Para uso acadêmico o certificado não é validado. Em produção, use
  // clienteRede.setCACert(...) com o certificado raiz do broker.
  clienteRede.setInsecure();
#endif
  mqtt.setServer(MQTT_HOST, MQTT_PORTA);
  mqtt.setCallback(aoReceberMensagem);
  mqtt.setBufferSize(512);
  mqtt.setKeepAlive(15);
  if (WiFi.status() == WL_CONNECTED) conectaMQTT();
  tReconexao = millis();
}

void loop() {
  mantemConexao();      // MQTT + reconexão a cada 5 s
  leSensorOptico();     // MAX30101 contínuo
  leTemperatura();      // MLX90614 a cada 1 s
  leSimulacao();        // potenciômetros (somente no modo de simulação)
  avaliaAlerta();       // faixas de referência a cada 1 s
  atualizaAtuadores();  // buzzer e LED
  publicaSinais();      // JSON a cada 5 s
  leSerial();           // comandos de simulação

  if (!relogioOk && time(nullptr) > 1700000000) {
    relogioOk = true;
    Serial.println("[NTP] Relogio sincronizado");
  }
}
