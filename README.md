# Monitoramento de Saúde em Tempo Real com IoT

Protótipo acadêmico que mede **frequência cardíaca**, **saturação de oxigênio (SpO2)** e **temperatura corporal** com sensores de baixo custo ligados a um **ESP32**, publica os dados pela Internet usando o protocolo **MQTT** e aciona alarmes locais (buzzer e LED) quando algum sinal vital sai da faixa normal. Um painel em **Node-RED** mostra os dados em tempo real e envia comandos de volta ao dispositivo.

Projeto da disciplina **Objetos Inteligentes Conectados** – Análise e Desenvolvimento de Sistemas – Universidade Presbiteriana Mackenzie, 2026.

> ⚠️ Protótipo com finalidade acadêmica e de demonstração. **Não é um dispositivo médico certificado.**

- 🎥 Vídeo-demonstração: https://www.youtube.com/watch?v=LN8Gy2SR67U
- 🧪 Simulação no Wokwi: https://wokwi.com/projects/482702003057577985 (arquivos na pasta [`simulacao-wokwi`](simulacao-wokwi))
- 📄 Artigo: [`docs/artigo.pdf`](docs/artigo.pdf)

---

## Sumário

1. [Como funciona](#1-como-funciona)
2. [Hardware](#2-hardware)
3. [Montagem](#3-montagem)
4. [Software e estrutura do repositório](#4-software-e-estrutura-do-repositório)
5. [Comunicação: interfaces, protocolos e MQTT](#5-comunicação-interfaces-protocolos-e-mqtt)
6. [Como reproduzir](#6-como-reproduzir)
7. [Testes e medição dos tempos de resposta](#7-testes-e-medição-dos-tempos-de-resposta)
8. [Autor](#8-autor)

---

## 1. Como funciona

![Arquitetura](docs/arquitetura.jpg)

O sistema tem três camadas:

- **Percepção:** o MAX30101 (frequência cardíaca e SpO2) e o MLX90614 (temperatura sem contato) entregam as leituras ao ESP32 pelo barramento I²C.
- **Rede:** o ESP32 processa os sinais, avalia as faixas de referência e publica os dados via Wi-Fi em um *broker* MQTT.
- **Aplicação:** o painel Node-RED assina os tópicos, mostra indicadores e gráficos e envia comandos (silenciar, acionar, parar).

O ciclo do firmware é mostrado no fluxograma abaixo. Todas as tarefas usam temporização sem bloqueio (`millis()`), e a lógica de alerta roda no próprio ESP32, de modo que o alarme local funciona mesmo sem Internet.

![Fluxograma](docs/fluxograma.png)

| Etapa | O que acontece |
| --- | --- |
| Leitura do MAX30101 | Contínua, 25 amostras/s efetivas. Sem dedo (IR abaixo do limiar), a leitura é marcada como inválida. |
| Frequência cardíaca | Intervalo entre picos do sinal infravermelho, média dos últimos 4 batimentos. |
| SpO2 | Algoritmo da Maxim aplicado a cada 100 amostras (4 s). |
| Temperatura | MLX90614 lido a cada 1 s; publica-se a média das últimas 5 leituras + ajuste `TEMP_OFFSET`. |
| Publicação | JSON no tópico `sinais` a cada 5 s. |
| Alerta | Valor fora da faixa por **10 s seguidos** dispara o alerta; volta ao normal após 10 s dentro da faixa. |

Faixas padrão (editáveis em `config.h`): FC entre 50 e 120 bpm, SpO2 ≥ 92%, temperatura < 37,8 °C.

### Comportamento dos atuadores

| Situação | Buzzer (GPIO 25) | LED (GPIO 26) |
| --- | --- | --- |
| Sinais dentro da faixa | Desligado | Apagado |
| Sem dedo no sensor | Desligado | Apagado |
| Alerta ativo | Bipes de 2 kHz a cada 0,5 s | Piscando (2 vezes/s) |
| Alerta silenciado pelo painel | Desligado por 5 min | Piscando |
| Acionamento remoto | Bipes até o comando `parar` | Piscando |
| Sem conexão com o broker | Segue a lógica local | Aceso contínuo (alerta tem prioridade) |

---

## 2. Hardware

| Item | Qtd. | Especificação | Função |
| --- | --- | --- | --- |
| ESP32-DevKitC (ESP32-WROOM-32) | 1 | Dual-core 240 MHz, Wi-Fi 802.11 b/g/n, lógica 3,3 V | Processamento e comunicação MQTT |
| Módulo MAX30101 (ou MAX30102) | 1 | Oxímetro óptico, I²C, endereço 0x57 | Frequência cardíaca e SpO2 |
| Módulo MLX90614 (versão 3 V, ex.: GY-906) | 1 | Termômetro IR, resolução 0,02 °C, I²C, endereço 0x5A | Temperatura corporal |
| Buzzer piezoelétrico **passivo** | 1 | 3,3 V, acionado por PWM | Alarme sonoro |
| LED vermelho 5 mm | 1 | ~2 V, 20 mA nominal | Indicador visual |
| Resistor 220 Ω | 1 | 1/4 W | Limita a corrente do LED (~6 mA) |
| Protoboard 830 pontos | 1 | — | Montagem sem solda |
| Jumpers macho-macho | 15 | 10–20 cm | Ligações |
| Cabo micro-USB + fonte 5 V/1 A ou power bank | 1 | — | Alimentação e programação |

Datasheets: [ESP32](https://www.espressif.com/en/support/documents/technical-documents) · [MAX30101](https://www.analog.com/en/products/max30101.html) · MLX90614 (Melexis, rev. 001, 2006)

Não foi usada impressão 3D nem caixa: o protótipo é montado em protoboard.

---

## 3. Montagem

![Montagem na protoboard](docs/montagem.png)

| Componente | Pino do componente | Pino do ESP32 | Observação |
| --- | --- | --- | --- |
| MAX30101 | VIN / GND | 3V3 / GND | Alimentação |
| MAX30101 | SDA / SCL | GPIO 21 / GPIO 22 | I²C, endereço 0x57 |
| MLX90614 | VIN / GND | 3V3 / GND | Versão de 3 V |
| MLX90614 | SDA / SCL | GPIO 21 / GPIO 22 | Mesmo barramento, endereço 0x5A |
| Buzzer | + / − | GPIO 25 / GND | PWM |
| LED | Ânodo / Cátodo | GPIO 26 / GND | Resistor de 220 Ω em série |

Os módulos *breakout* já trazem os resistores de *pull-up* do I²C.

![Esquema eletrônico](docs/esquema.png)

---

## 4. Software e estrutura do repositório

```
├── firmware/
│   └── monitor_saude/
│       ├── monitor_saude.ino     # firmware do ESP32
│       └── config.example.h      # modelo de configuração (copiar para config.h)
├── simulacao-wokwi/              # mesmo firmware no simulador Wokwi (potenciômetros no lugar dos sensores)
├── node-red/
│   └── fluxo_painel.json         # painel, comandos e medição de tempos
├── docs/                         # figuras do artigo (arquitetura, montagem, fluxograma)
└── README.md
```

### Firmware (`firmware/monitor_saude`)

Escrito em C/C++ na Arduino IDE 2. Principais funções:

| Função | Responsabilidade |
| --- | --- |
| `setup()` | Inicia I²C a 100 kHz, sensores, PWM do buzzer, Wi-Fi, NTP e MQTT |
| `loop()` | Chama as tarefas abaixo sem bloqueio |
| `mantemConexao()` | Processa o MQTT e reconecta a cada 5 s se cair |
| `leSensorOptico()` | Lê o FIFO do MAX30101, detecta dedo, calcula FC e SpO2 |
| `leTemperatura()` | Lê o MLX90614 a cada 1 s e calcula a média |
| `avaliaAlerta()` | Compara com as faixas a cada 1 s; dispara/encerra alertas |
| `atualizaAtuadores()` | Controla buzzer e LED conforme a tabela da seção 1 |
| `publicaSinais()` | Publica o JSON de sinais a cada 5 s |
| `aoReceberMensagem()` | Trata comandos MQTT e responde com `ack` |
| `publicaMedicao()` | Leitura sob demanda para medir latência dos sensores |
| `leSerial()` | Comandos de simulação pelo Monitor Serial |

Bibliotecas (instalar pelo Gerenciador de Bibliotecas da Arduino IDE):

| Biblioteca | Uso |
| --- | --- |
| SparkFun MAX3010x Pulse and Proximity Sensor Library | Leitura do MAX30101, `checkForBeat()` e algoritmo de SpO2 |
| Adafruit MLX90614 Library | Leitura do MLX90614 |
| PubSubClient (Nick O'Leary) | Cliente MQTT |
| ArduinoJson (Benoit Blanchon), versão 7 | Montagem e leitura de JSON |
| WiFi / WiFiClientSecure | Já incluídas no pacote ESP32 |

### Painel (`node-red/fluxo_painel.json`)

Usa o Node-RED com o pacote **node-red-dashboard**. Contém:

- indicadores de FC, SpO2 e temperatura e gráfico histórico;
- estado do dispositivo (`online`/`offline`) e último alerta, com notificação;
- botões **Silenciar**, **Acionar** e **Parar**;
- botões de medição (**Medir MAX30101**, **Medir MLX90614**, **Testar buzzer**, **Testar LED**) e uma tabela com o tempo de resposta de cada medida e a média.

---

## 5. Comunicação: interfaces, protocolos e MQTT

| Interface | Onde | Detalhe |
| --- | --- | --- |
| I²C | ESP32 ↔ sensores | GPIO 21 (SDA), GPIO 22 (SCL), 100 kHz, endereços 0x57 e 0x5A |
| PWM (LEDC) | ESP32 → buzzer | GPIO 25, tom de 2 kHz |
| GPIO digital | ESP32 → LED | GPIO 26 |
| Wi-Fi 802.11 b/g/n + TCP/IP | ESP32 ↔ roteador ↔ Internet | Cliente DHCP |
| MQTT 3.1.1 sobre TCP | ESP32 ↔ broker ↔ Node-RED | Porta 1883 (testes) ou 8883 com TLS (HiveMQ Cloud) |
| NTP | ESP32 → servidor de hora | Carimbo de tempo das mensagens (`ts`) |
| Serial USB, 115200 baud | ESP32 ↔ computador | Logs e comandos de simulação |

![Troca de mensagens MQTT](docs/sequencia_mqtt.png)

### Tópicos MQTT

O prefixo `saude/paciente01` é definido por `TOPICO_BASE` em `config.h`.

| Tópico | Direção | Conteúdo | QoS / retenção |
| --- | --- | --- | --- |
| `saude/paciente01/sinais` | ESP32 → broker | JSON a cada 5 s | QoS 0 |
| `saude/paciente01/alerta` | ESP32 → broker | Início/fim de alerta | QoS 0 |
| `saude/paciente01/status` | ESP32 → broker | `online`; `offline` publicado pelo broker (LWT) | QoS 1, retido |
| `saude/paciente01/comando` | broker → ESP32 | Comandos (texto ou JSON) | QoS 1 na assinatura |
| `saude/paciente01/ack` | ESP32 → broker | Confirmação com horário da ação do atuador | QoS 0 |
| `saude/paciente01/medicao` | ESP32 → broker | Leitura sob demanda com horário da leitura | QoS 0 |

### Formato das mensagens

```jsonc
// sinais
{"bpm": 78, "spo2": 97, "temp": 36.6, "valido": true, "dedo": true, "alerta": false, "ts": 1762099200123}
// alerta
{"evento": "inicio", "sinal": "temperatura", "valor": 38.2, "ts": 1762099205123}
// comando (texto simples também é aceito: "silenciar")
{"acao": "acionar", "id": "1762099210000", "t0": 1762099210000}
// ack
{"acao": "acionar", "id": "1762099210000", "t0": 1762099210000, "t_acao": 1762099210048}
// comando de medição e resposta
{"acao": "medir", "sensor": "mlx90614", "id": "1762099220000", "t0": 1762099220000}
{"sensor": "mlx90614", "valor": 36.4, "t_leitura": 1762099220041, "id": "1762099220000", "t0": 1762099220000}
```

Comandos aceitos: `silenciar`, `acionar`, `parar`, `teste_buzzer`, `teste_led`, `medir`.

A PubSubClient publica apenas com QoS 0, mas assina com QoS 1 e permite configurar a mensagem de "última vontade" (*Last Will and Testament*). Por isso o estado `offline` é registrado no broker na conexão e publicado por ele se o ESP32 cair sem aviso.

---

## 6. Como reproduzir

### 6.1 Firmware

1. Instale a [Arduino IDE 2](https://www.arduino.cc/en/software).
2. Em **Arquivo → Preferências → URLs adicionais**, adicione  
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
3. Em **Ferramentas → Placa → Gerenciador de placas**, instale **esp32** (Espressif Systems).
4. Instale as quatro bibliotecas da seção 4.
5. Abra `firmware/monitor_saude/monitor_saude.ino`.
6. Copie `config.example.h` para `config.h` (mesma pasta) e preencha Wi-Fi e broker. Em broker público, troque `TOPICO_BASE` por algo único.
7. Selecione a placa **ESP32 Dev Module** e a porta COM; clique em **Carregar**.
8. Abra o **Monitor Serial** a 115200 baud e confira as mensagens `[MAX30101] ok`, `[MLX90614] ok`, `[WiFi] IP` e `[MQTT] ... ok`.

> Se a placa não aparecer na porta COM, instale o driver USB-serial (CP210x ou CH340, conforme a placa). Se o upload travar em "Connecting...", segure o botão **BOOT** até começar a gravar.

### 6.2 Painel Node-RED

1. Instale o [Node.js](https://nodejs.org) (versão LTS) e, no terminal: `npm install -g --unsafe-perm node-red`
2. Rode `node-red` e abra `http://localhost:1880`.
3. Menu ☰ → **Manage palette → Install** → `node-red-dashboard`.
4. Menu ☰ → **Import** → selecione `node-red/fluxo_painel.json` → **Deploy**.
5. Se mudou o broker ou o `TOPICO_BASE`, ajuste o nó de configuração **Broker MQTT** e os tópicos dos nós MQTT.
6. Abra o painel em `http://localhost:1880/ui`.

### 6.3 Conferir as mensagens

Use o [MQTT Explorer](https://mqtt-explorer.com/) conectado ao mesmo broker e assine `saude/paciente01/#`.

---

## 7. Testes e medição dos tempos de resposta

### Modo de simulação (sem os sensores)

Com `#define SIMULACAO_POT 1` em `config.h`, se um sensor não for encontrado, o firmware lê potenciômetros nos pinos GPIO 34 (FC, 40–160 bpm), GPIO 35 (temperatura, 35–40 °C) e GPIO 32 (SpO2, 80–100 %). É assim que o projeto roda no Wokwi (pasta `simulacao-wokwi`).

### Simular sinais alterados (sem mexer no paciente)

No Monitor Serial (opção "Nova linha"):

```
sim temp 38.2     → temperatura simulada (dispara alerta após 10 s)
sim fc 135        → frequência cardíaca simulada
sim spo2 88       → SpO2 simulada
sim off           → volta às leituras reais
```

### Medir os tempos de resposta

No painel, grupo **Medição de tempos de resposta**:

1. Clique em **Zerar medições**.
2. Clique 4 vezes em cada botão: **Medir MAX30101**, **Medir MLX90614**, **Testar buzzer** e **Testar LED**.
3. A tabela mostra cada medida e o **tempo médio** por sensor/atuador. O CSV aparece na aba *debug* do Node-RED.

Como cada tempo é calculado:

- **Sensor:** horário da leitura no ESP32 (`t_leitura`) → chegada da mensagem ao Node-RED.
- **Atuador:** envio do comando pelo painel (`t0`) → instante em que o ESP32 acionou o atuador (`t_acao`).
- **Ida e volta:** envio do comando → chegada da resposta ao painel. Não depende do acerto dos relógios.

Os dois primeiros tempos dependem de o relógio do ESP32 (NTP) e o do computador estarem sincronizados. No Windows: **Configurações → Hora e idioma → Sincronizar agora**.

---

## 8. Autor

**Gustavo Soares da Cunha** – Universidade Presbiteriana Mackenzie  
Coautor: André Luis de Oliveira

Licença MIT.
