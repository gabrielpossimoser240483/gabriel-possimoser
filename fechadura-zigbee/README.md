# Fechadura FR 220 no Zigbee (ESP32-C6 Super Mini)

A C6 entra na rede Zigbee como uma **fechadura**. Quando chega o comando "trancar" ou
"destrancar", ela fecha um **contato seco** em paralelo com o botão oval 🔓/🔒 do lado
de dentro da FR 220. A fechadura acha que alguém apertou o botão e faz o resto.

A digital, a senha e a chave continuam funcionando normalmente.

## Ligações

```
ESP32-C6 Super Mini                    Fechadura FR 220
───────────────────                    ────────────────
GPIO4 ──[1kΩ]──► PC817 pino 1 (ânodo)
GND ───────────► PC817 pino 2 (cátodo)
                 PC817 pino 4 (coletor) ──► contato do botão oval (lado +)
                 PC817 pino 3 (emissor) ──► contato do botão oval (lado GND)
```

- Use o multímetro para ver qual lado do botão é o GND (0V) e qual tem tensão.
  O **emissor (pino 3) vai no lado GND**. Se inverter, não funciona (mas não queima).
- Se usar um **módulo relé** em vez do PC817: COM e NA do relé nos dois contatos do botão.
  Se o relé ligar com nível baixo, mude `CONTATO_ATIVO_EM_ALTO` para `false`.
- **Não ligue nada no "Bloqueio entrada".**

### Opcional: sensor de trancado (recomendado)
O botão da fechadura **alterna** o estado. Sem sensor, a placa só "lembra" o último
estado que ela mesma mandou. Se alguém abrir pela digital, o Home Assistant vai
mostrar o estado errado até o próximo comando.

Com um reed switch + ímã que **fecha quando está trancado**:
`reed switch` entre um GPIO (ex.: GPIO5) e o GND, e no código
`#define PINO_SENSOR_TRANCADO 5`.

### Opcional: nível das pilhas
`+pilhas ──[1MΩ]──┬──[470kΩ]── GND` e o ponto do meio no GPIO0.
No código: `#define USAR_LEITURA_BATERIA true`.

## Alimentação (importante)

Nesta versão a C6 fica **sempre acordada**, gastando ~25 mA. Nas 4 pilhas AA da
fechadura isso dura **poucos dias**, e quando acabar a fechadura também fica sem pilha.

- **Recomendado:** alimentar a C6 por uma fonte USB 5V (carregador de celular).
- Se ligar mesmo nas pilhas: **nunca no pino 5V** (pilhas novas dão até 6,4V).
  Use um regulador HT7333 no pino 3V3 e tire o LED de power da placa.

## Gravando

1. Instale a **Arduino IDE 2**.
2. Em *Preferências → URLs adicionais*, coloque:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
3. Em *Gerenciador de placas*, instale **esp32 by Espressif**, versão **4.0.0 ou mais nova**.
4. Abra `fechadura-zigbee.ino` e configure em *Ferramentas*:
   - Placa: **ESP32C6 Dev Module**
   - Zigbee mode: **Zigbee ED (end device)**
   - Partition Scheme: **Zigbee 4MB with spiffs**
   - USB CDC On Boot: **Enabled**
5. Ligue a C6 no USB e clique em **Carregar**.
   Se não reconhecer, segure **BOOT**, aperte **RESET**, solte o BOOT e tente de novo.
6. Abra o *Monitor Serial* em 115200 para ver as mensagens.

## Pareando

- **ZHA (Home Assistant):** *Configurações → Dispositivos → Adicionar dispositivo Zigbee*.
- **Zigbee2MQTT:** clique em *Permit join*.

Ligue a C6. Ela aparece como uma fechadura (`lock.xxx`) com botões Trancar e Destrancar.

Botão **BOOT** da placa:
- aperto curto: dá um pulso de teste (bom para testar na bancada);
- segurar 3 segundos: apaga o pareamento para parear de novo.

## Teste na bancada (antes de abrir a fechadura)

1. Ligue só a C6 + PC817 e um multímetro em modo continuidade nos pinos 3 e 4 do PC817.
2. Aperte BOOT rapidinho: o multímetro deve apitar por ~0,3 s.
3. Pareie e mande "destrancar" pelo Home Assistant: deve apitar de novo.

Só depois disso, solde nos contatos do botão oval.
