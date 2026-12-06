# Simulação no Wokwi

Esta pasta roda o mesmo firmware do projeto no simulador online [Wokwi](https://wokwi.com), sem hardware físico.
Como o Wokwi não tem os sensores MAX30101 e MLX90614, o firmware entra no **modo de simulação**
(`SIMULACAO_POT = 1` em `config.h`) e lê três potenciômetros no lugar deles:

| Potenciômetro | Pino | Faixa simulada |
| --- | --- | --- |
| FC | GPIO 34 | 40 a 160 bpm |
| Temperatura | GPIO 35 | 35,0 a 40,0 °C |
| SpO2 | GPIO 32 | 80 a 100 % |

O buzzer (GPIO 25), o LED (GPIO 26), a lógica de alerta e toda a comunicação MQTT são os mesmos do protótipo físico.
O Wokwi dá acesso à Internet pela rede `Wokwi-GUEST`, então as mensagens chegam de verdade ao broker `broker.hivemq.com`
e ao painel Node-RED.

## Como usar
1. Em wokwi.com, crie um projeto **ESP32** (ou abra o link do projeto indicado no README principal).
2. Cole `sketch.ino`, `diagram.json` e `libraries.txt`, e crie a aba `config.h` com o conteúdo deste arquivo.
3. Clique em ▶ (Start). No monitor serial devem aparecer `[WiFi] IP` e `[MQTT] ... ok`.
4. Gire os potenciômetros: valores fora da faixa por 10 s disparam o alerta (buzzer + LED piscando).
