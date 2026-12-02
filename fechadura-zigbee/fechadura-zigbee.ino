/*
 * Fechadura Intelbras FR 220 -> Zigbee (ESP32-C6 Super Mini)
 *
 * A placa entra no Zigbee como uma FECHADURA (Door Lock). Quando o Home Assistant
 * manda "trancar" ou "destrancar", a C6 fecha um CONTATO SECO (optoacoplador ou
 * rele) por alguns milissegundos, em paralelo com o botao oval 🔓/🔒 da fechadura.
 * Para a fechadura, e como se alguem tivesse apertado o botao.
 *
 * Arduino IDE (core "esp32" da Espressif, versao 4.0.0 ou mais nova):
 *   Placa ............ ESP32C6 Dev Module
 *   Zigbee mode ...... Zigbee ED (end device)
 *   Partition Scheme . Zigbee 4MB with spiffs
 *   USB CDC On Boot .. Enabled
 *
 * Botao BOOT da placa:
 *   - aperto curto ........ da um pulso de teste no contato
 *   - segurar 3 segundos .. apaga o pareamento Zigbee (para parear de novo)
 *
 * Veja o README.md desta pasta para as ligacoes.
 */

#include <Arduino.h>
#ifndef ZIGBEE_MODE_ED
#error "Selecione Tools -> Zigbee mode -> Zigbee ED (end device)"
#endif

#include "Zigbee.h"

/* ======================= CONFIGURACAO ======================= */

// Pino que fecha o contato seco (vai no optoacoplador PC817 ou no rele).
#define PINO_CONTATO 4
// true = o contato fecha com o pino em nivel ALTO (PC817, maioria dos reles "high level trigger")
// false = o contato fecha com o pino em nivel BAIXO (reles "low level trigger")
#define CONTATO_ATIVO_EM_ALTO true
// Quanto tempo o "botao" fica apertado (ms).
#define TEMPO_PULSO_MS 300

// Sensor de estado da fechadura (opcional, mas recomendado).
// Ligue aqui um contato que FECHA (vai pro GND) quando a porta esta TRANCADA,
// por exemplo um reed switch + ima no trinco. Use -1 se nao tiver sensor.
#define PINO_SENSOR_TRANCADO -1
// Tempo maximo esperando o sensor confirmar depois do pulso (ms).
#define TEMPO_CONFIRMACAO_MS 5000

// Leitura das pilhas da fechadura (opcional).
// Divisor: +pilhas --[1M]--+--[470k]-- GND, ponto do meio no PINO_BATERIA.
#define USAR_LEITURA_BATERIA false
#define PINO_BATERIA 0
#define DIVISOR_BATERIA ((1000.0f + 470.0f) / 470.0f)
#define BATERIA_CHEIA_MV 6200  // 4 pilhas AA novas
#define BATERIA_VAZIA_MV 4600  // 4 x 1,15V
#define INTERVALO_BATERIA_MS (30UL * 60UL * 1000UL)  // a cada 30 min

#define ENDPOINT_FECHADURA 1

/* ============================================================ */

ZigbeeDoorLock fechadura = ZigbeeDoorLock(ENDPOINT_FECHADURA);

// Comando recebido do Zigbee, executado no loop() (o callback do Zigbee tem que ser rapido).
enum Comando : uint8_t { NENHUM, TRANCAR, DESTRANCAR };
volatile Comando comandoPendente = NENHUM;
volatile ZigbeeDoorLockState estadoAntesDoComando = DOOR_LOCK_STATE_UNDEFINED;

bool temSensor() {
  return PINO_SENSOR_TRANCADO >= 0;
}

bool sensorTrancado() {
  return digitalRead(PINO_SENSOR_TRANCADO) == LOW;
}

void contatoAberto() {
  digitalWrite(PINO_CONTATO, CONTATO_ATIVO_EM_ALTO ? LOW : HIGH);
}

void pulsarContato() {
  Serial.println("Pulso no contato seco");
  digitalWrite(PINO_CONTATO, CONTATO_ATIVO_EM_ALTO ? HIGH : LOW);
  delay(TEMPO_PULSO_MS);
  contatoAberto();
}

/* ---------- Callbacks do Zigbee (rodam no contexto da pilha Zigbee) ---------- */

bool aoTrancar() {
  estadoAntesDoComando = fechadura.getLockState();
  comandoPendente = TRANCAR;
  return true;
}

bool aoDestrancar() {
  estadoAntesDoComando = fechadura.getLockState();
  comandoPendente = DESTRANCAR;
  return true;
}

/* ---------- Execucao dos comandos ---------- */

void executarComando(bool trancar, ZigbeeDoorLockState antes) {
  Serial.printf("Comando: %s\r\n", trancar ? "TRANCAR" : "DESTRANCAR");

  if (temSensor()) {
    // Com sensor: so aperta o botao se precisar, e confere o resultado.
    if (sensorTrancado() != trancar) {
      pulsarContato();
      unsigned long inicio = millis();
      while (sensorTrancado() != trancar && millis() - inicio < TEMPO_CONFIRMACAO_MS) {
        delay(50);
      }
    }
    bool real = sensorTrancado();
    fechadura.setLockState(real ? DOOR_LOCK_STATE_LOCKED : DOOR_LOCK_STATE_UNLOCKED);
    if (real != trancar) {
      Serial.println("ATENCAO: a fechadura nao confirmou o comando");
    }
    return;
  }

  // Sem sensor: o botao da fechadura alterna (tranca/destranca), entao so aperta
  // quando o estado conhecido for diferente do pedido.
  bool jaEsta = (trancar && antes == DOOR_LOCK_STATE_LOCKED) || (!trancar && antes == DOOR_LOCK_STATE_UNLOCKED);
  if (!jaEsta) {
    pulsarContato();
  } else {
    Serial.println("Ja estava nesse estado, nao apertei o botao");
  }
}

/* ---------- Estado alterado na propria fechadura (digital, senha, chave) ---------- */

bool ultimoSensor = false;

void verificarSensor() {
  if (!temSensor()) {
    return;
  }
  bool agora = sensorTrancado();
  if (agora == ultimoSensor) {
    return;
  }
  delay(50);  // debounce
  if (sensorTrancado() != agora) {
    return;
  }
  ultimoSensor = agora;
  Serial.printf("Fechadura %s localmente\r\n", agora ? "trancada" : "destrancada");
  fechadura.setLockState(agora ? DOOR_LOCK_STATE_LOCKED : DOOR_LOCK_STATE_UNLOCKED);
  fechadura.reportOperationEvent(DOOR_LOCK_SOURCE_INDETERMINATE, agora ? DOOR_LOCK_EVENT_LOCK : DOOR_LOCK_EVENT_UNLOCK);
}

/* ---------- Bateria ---------- */

uint32_t lerBateriaMv() {
  uint32_t soma = 0;
  for (int i = 0; i < 8; i++) {
    soma += analogReadMilliVolts(PINO_BATERIA);
    delay(2);
  }
  return (uint32_t)((soma / 8) * DIVISOR_BATERIA);
}

uint8_t porcentagemBateria(uint32_t mv) {
  if (mv >= BATERIA_CHEIA_MV) {
    return 100;
  }
  if (mv <= BATERIA_VAZIA_MV) {
    return 0;
  }
  return (uint8_t)((mv - BATERIA_VAZIA_MV) * 100UL / (BATERIA_CHEIA_MV - BATERIA_VAZIA_MV));
}

unsigned long ultimaBateria = 0;

void reportarBateria() {
  uint32_t mv = lerBateriaMv();
  uint8_t pct = porcentagemBateria(mv);
  Serial.printf("Pilhas: %lu mV (%u%%)\r\n", (unsigned long)mv, pct);
  fechadura.setBatteryVoltage((uint8_t)min<uint32_t>(mv / 100, 255));
  fechadura.setBatteryPercentage(pct);
  fechadura.reportBatteryPercentage();
}

/* ---------- Arduino ---------- */

void setup() {
  Serial.begin(115200);

  pinMode(PINO_CONTATO, OUTPUT);
  contatoAberto();
  pinMode(BOOT_PIN, INPUT_PULLUP);
  if (temSensor()) {
    pinMode(PINO_SENSOR_TRANCADO, INPUT_PULLUP);
  }

  fechadura.setManufacturerAndModel("DIY", "FR220-Zigbee");
  fechadura.setLockType(DOOR_LOCK_TYPE_RIM);  // fechadura de sobrepor
  fechadura.onLock(aoTrancar);
  fechadura.onUnlock(aoDestrancar);
  fechadura.setAttributePersistent(EZB_ZCL_CLUSTER_ID_DOOR_LOCK, EZB_ZCL_ATTR_DOOR_LOCK_LOCK_STATE_ID);

  if (USAR_LEITURA_BATERIA) {
    uint32_t mv = lerBateriaMv();
    fechadura.setPowerSource(ZB_POWER_SOURCE_BATTERY, porcentagemBateria(mv), (uint8_t)min<uint32_t>(mv / 100, 255));
  }

  Zigbee.addEndpoint(&fechadura);

  Serial.println("Iniciando Zigbee...");
  if (!Zigbee.begin()) {
    Serial.println("Falha ao iniciar o Zigbee, reiniciando...");
    delay(1000);
    ESP.restart();
  }

  Serial.println("Procurando a rede Zigbee (deixe o Home Assistant em modo de pareamento)");
  while (!Zigbee.connected()) {
    Serial.print(".");
    delay(200);
    if (digitalRead(BOOT_PIN) == LOW) {
      break;  // deixa o loop() tratar o reset de fabrica
    }
  }
  Serial.println();
  Serial.println("Conectado!");

  // Estado inicial
  if (temSensor()) {
    ultimoSensor = sensorTrancado();
    fechadura.setLockState(ultimoSensor ? DOOR_LOCK_STATE_LOCKED : DOOR_LOCK_STATE_UNLOCKED);
  } else if (fechadura.restoreLockState() == DOOR_LOCK_STATE_UNLOCKED) {
    fechadura.setUnlocked();
  } else {
    fechadura.setLocked();
  }

  if (USAR_LEITURA_BATERIA) {
    reportarBateria();
    ultimaBateria = millis();
  }
}

void loop() {
  // Comando vindo do Zigbee
  if (comandoPendente != NENHUM) {
    bool trancar = (comandoPendente == TRANCAR);
    ZigbeeDoorLockState antes = estadoAntesDoComando;
    comandoPendente = NENHUM;
    executarComando(trancar, antes);
  }

  verificarSensor();

  // Botao BOOT: curto = pulso de teste, 3 s = apagar pareamento
  if (digitalRead(BOOT_PIN) == LOW) {
    delay(100);
    unsigned long inicio = millis();
    while (digitalRead(BOOT_PIN) == LOW) {
      delay(50);
      if (millis() - inicio > 3000) {
        Serial.println("Apagando pareamento Zigbee e reiniciando...");
        delay(500);
        Zigbee.factoryReset();
      }
    }
    pulsarContato();
    if (!temSensor()) {
      // Sem sensor, assume que o botao alternou o estado
      if (fechadura.isLocked()) {
        fechadura.setUnlocked();
      } else {
        fechadura.setLocked();
      }
    }
  }

  if (USAR_LEITURA_BATERIA && millis() - ultimaBateria > INTERVALO_BATERIA_MS) {
    ultimaBateria = millis();
    reportarBateria();
  }

  delay(20);
}
