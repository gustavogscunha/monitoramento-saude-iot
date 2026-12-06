// =============================================================================
//  config.example.h  –  Copie este arquivo para "config.h" e preencha os dados.
//  O arquivo config.h está no .gitignore para que senhas não vão para o GitHub.
// =============================================================================
#pragma once

// ---------------- Rede Wi-Fi ----------------
#define WIFI_SSID      "NOME_DA_REDE"
#define WIFI_SENHA     "SENHA_DA_REDE"

// ---------------- Broker MQTT ----------------
// Desenvolvimento: broker público, sem TLS (porta 1883).
// Versão final: HiveMQ Cloud, com TLS (porta 8883) e usuário/senha.
#define MQTT_USAR_TLS  0                       // 0 = sem TLS, 1 = com TLS
#define MQTT_HOST      "broker.hivemq.com"     // ex.: "xxxxxxxx.s1.eu.hivemq.cloud"
#define MQTT_PORTA     1883                    // 8883 quando MQTT_USAR_TLS = 1
#define MQTT_USUARIO   ""                      // vazio = sem autenticação
#define MQTT_SENHA     ""

// Identificação do paciente/dispositivo: forma o prefixo dos tópicos.
// Em broker público, troque por algo único (ex.: "saude/gustavo-10415230")
// para não receber mensagens de outras pessoas.
#define TOPICO_BASE    "saude/paciente01"

// ---------------- Faixas de referência dos alertas ----------------
#define FC_MIN         50      // bpm
#define FC_MAX         120     // bpm
#define SPO2_MIN       92      // %
#define TEMP_MAX       37.8f   // °C (alerta quando temperatura >= TEMP_MAX)

// Ajuste de temperatura pele -> corpo, obtido na validação com termômetro comercial.
#define TEMP_OFFSET    0.0f    // °C, somado à leitura do MLX90614

// Limiar do sinal infravermelho para considerar que há um dedo no sensor.
// Ajuste olhando o Monitor Serial (valor "IR=" com e sem o dedo).
#define LIMIAR_DEDO    50000

// ---------------- Modo de simulação (Wokwi ou bancada sem sensores) ----------------
// Com SIMULACAO_POT = 1, se um sensor não for encontrado no barramento I2C,
// seus valores passam a vir de potenciômetros ligados às entradas analógicas:
//   GPIO 34 -> frequência cardíaca (40 a 160 bpm)
//   GPIO 35 -> temperatura (35,0 a 40,0 °C)
//   GPIO 32 -> SpO2 (80 a 100 %)
#define SIMULACAO_POT  0
