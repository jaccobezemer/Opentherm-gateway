# OpenTherm Gateway

![DEVICE: LILYGO T7-S3](https://img.shields.io/badge/DEVICE-LILYGO%20T7--S3-8A2BE2) ![MCU: ESP32-S3](https://img.shields.io/badge/MCU-ESP32--S3-8A2BE2)
![OS: FreeRTOS](https://img.shields.io/badge/OS-FreeRTOS-green) ![SDK: ESP-IDF v5.x](https://img.shields.io/badge/SDK-ESP--IDF%20v5.x-blue) ![PROTOCOL: OpenTherm](https://img.shields.io/badge/PROTOCOL-OpenTherm-orange)

In-line OpenTherm-gateway op een **LilyGO T7-S3** met ESP-IDF. Hangt tussen je
OpenTherm-thermostaat en je CV-ketel, geeft al het verkeer **ongewijzigd** door en laat je
meelezen via een webinterface.

## Functies

- **Monitor mode** — elk frame wordt byte-voor-byte doorgegeven. De thermostaat blijft volledig
  de baas over je CV; er wordt niets aangepast.
- **Live statuspagina** — vlam, CV, warm water, setpoint, aanvoer- en retourtemperatuur,
  modulatie, waterdruk, buitentemperatuur, tapwaterdebiet. Via WebSocket, elke seconde bijgewerkt.
  Een waarde verschijnt pas als de thermostaat erom vraagt en de ketel hem levert.
- **Tapwaterdebiet opvragen** (optioneel, standaard uit) — de gateway vraagt het debiet dan zelf bij
  de ketel op, zie [Tapwaterdebiet](#tapwaterdebiet).
- **Framemonitor** — alle frames in `T80190000` / `B40190BE7`-formaat, met gedecodeerd
  berichttype, data-ID en waarde. Pauzeerbaar, filterbaar, downloadbaar als CSV.
- **Hardware-getimede transmissie** — zenden gebeurt via de RMT-peripheral, dus zonder busy-wait
  en zonder jitter. Ontvangen via een GPIO-interrupt in IRAM, zodat frames ook tijdens een
  flash-write niet gemist worden.
- **Loopback-zelftest** — controleer de hele encode/decode-keten met één draadje, zonder CV.
- **OTA via de browser** — firmware uploaden op `/update`.
- **Captive portal** — geen credentials? Dan start het apparaat een setup-AP met DNS-hijack.
- **mDNS** — bereikbaar op `http://otgw.local`.

## Hardware

| Onderdeel | Opmerking |
|---|---|
| [LilyGO T7-S3](https://lilygo.cc/en-us/products/t7-s3) | ESP32-S3-WROOM-1-N16R8: 16 MB flash, 8 MB PSRAM (niet gebruikt) |
| DIYLess Master OpenTherm Shield | naar de **ketel** — de gateway doet zich voor als thermostaat |
| DIYLess Slave OpenTherm Shield | naar de **thermostaat** — de gateway doet zich voor als ketel |

De kit is verkrijgbaar als [ESP32/ESP8266 OpenTherm
Gateway](https://diyless.com/product/esp8266-opentherm-gateway). Die wordt geleverd met een WeMos
D1 mini expansion shield; met de T7-S3 draad je de vier signaallijnen los.

De antenne zit op de module. Zet de `PWR`-schakelaar naast de USB-connector op `ON`, anders krijgt
het bord geen voeding.

> **Voed de shields met 3V3, niet met 5 V.** DIYLess schrijft: *"depending on your microcontroller
> you can power up it with 3.3v or 5v"*. De ESP32-S3 is niet 5V-tolerant — op 5 V zet de
> uitgang van het shield 5 V op een GPIO en is de ESP waarschijnlijk stuk. Gebruik de 3V3-pin.

> **Het slave shield voedt je thermostaat niet.** Van de productpagina: *"Low power mode is
> supported only"*. De gateway wordt zelf uit de ESP gevoed en levert geen busvermogen. Een
> thermostaat die volledig op de bus teert komt niet op; een thermostaat met batterijen of eigen
> voeding wel.

> **Dit is per constructie een in-line apparaat.** Passief parallel meeluisteren kan niet —
> OpenTherm is punt-tot-punt, waarbij de master met spanning moduleert en de slave met stroom.
> Staat de gateway uit of herstart hij, dan ziet de thermostaat een timeout en valt de ketel terug
> op zijn eigen regeling. Houd tijdens het ontwikkelen de originele bedrading beschikbaar.

## GPIO-pinout

De opdruk op de T7-S3 is het GPIO-nummer. Er zijn aan elke kant twee rijen; de plaatsen hieronder
gelden met de antenne boven en de module naar je toe.

| Define | GPIO | Plaats op het bord | Functie |
|---|---|---|---|
| `OT_MASTER_IN_GPIO` | 13 | rechts, binnenste rij, 4e | antwoord van de ketel binnen |
| `OT_MASTER_OUT_GPIO` | 14 | rechts, binnenste rij, 3e | verzoek naar de ketel uit |
| `OT_SLAVE_IN_GPIO` | 18 | links, binnenste rij, 4e | verzoek van de thermostaat binnen |
| `OT_SLAVE_OUT_GPIO` | 8 | links, binnenste rij, 6e | antwoord naar de thermostaat uit |
| `OT_DS18B20_GPIO` | 9 | links, buitenste rij, 9e | optionele 1-Wire sensor (nog niet gebruikt) |

3V3 zit links in de binnenste rij (8e), GND rechts in de binnenste rij (7e). Direct onder die GND
zit **5V**: niet verwisselen.

Alle pinnen staan in [`main/hardware.h`](main/hardware.h).

Niet gebruiken:

| GPIO | Reden |
|---|---|
| 0 | BOOT-knop |
| 2 | accuspanningsdeler |
| 3, 45, 46 | strapping |
| 17 | groene LED met 2 kΩ naar GND |
| 39 t/m 42 | JTAG (opdruk `TCK`, `TDO`, `TDI`, `TMS`) |
| 43, 44 | UART-console (opdruk `TXD`, `RXD`) |

GPIO13 en GPIO14 zitten ook op de Qwiic-connector; laat die dus leeg. GPIO5 en GPIO6 (opdruk `CLK`)
zijn vrijgehouden voor I2C.

Zie ook de [pinout](https://github.com/Xinyuan-LilyGO/T7-S3/blob/main/assets/image/t7-s3_v1.1_pinmap.jpg)
en het [schema](https://github.com/Xinyuan-LilyGO/T7-S3/tree/main/schematic) van LilyGO.

## Bedrading op breadboard

![Bedradingsschema: CV-ketel via het master shield en de thermostaat via het slave shield, beide naar de LilyGO T7-S3](docs/bedrading.svg)

> **De opdruk op de shields is geen GPIO-nummer.** `D1`, `D2`, `D6` en `D7` verwijzen naar de pinnen
> van de **WeMos D1 mini** waar ze normaal op stapelen. Volg de tabel hieronder.

> **Stapel de shields niet zomaar op de T7-S3.** De binnenste rijen hebben dezelfde volgorde als een
> D1 mini, dus het lijkt te passen. Maar shield-pad `D6` komt dan op GPIO17 (de LED) uit in plaats
> van op GPIO18, en het is niet nagegaan of de shields dan 3V3 of 5V krijgen.

De richting staat op de print: bij elke signaalpad staat een pijl. **Pijl naar binnen** betekent
dat de microcontroller daar leest, **pijl naar buiten** dat hij daar stuurt.

| Opdruk op het shield | Pijl | T7-S3-pin | Define |
|---|---|---|---|
| Master · `D2` | in | 13 | `OT_MASTER_IN_GPIO` |
| Master · `D1` | uit | 14 | `OT_MASTER_OUT_GPIO` |
| Master · `VCC` / `GND` | — | 3V3 / GND | — |
| Master · `B1` / `B2` | — | — | naar de **ketel** |
| Slave · `D6` | in | 18 | `OT_SLAVE_IN_GPIO` |
| Slave · `D7` | uit | 8 | `OT_SLAVE_OUT_GPIO` |
| Slave · `VCC` / `GND` | — | 3V3 / GND | — |
| Slave · schroefklem | — | — | naar de **thermostaat** |

Deze opdruk komt overeen met de officiële voorbeeldsketch van de gateway, die voor de master
`mIn = GPIO4` (D1-mini pin D2) en `mOut = GPIO5` (D1) gebruikt, en voor de slave `sIn = GPIO12`
(D6) en `sOut = GPIO13` (D7).

De OpenTherm-bus is polariteitsvrij: B1/B2 mag je omdraaien.

Twijfel je toch over de richting, dan kost verkeerd aansluiten niets zolang je op 3V3 zit, maar
dan sturen twee uitgangen tegen elkaar in. Zet tijdens het uitproberen **330 Ω in serie** in beide
signaaldraden; dat begrenst de stroom tot ~10 mA. Zie je uitsluitend framing errors op `/monitor`,
draai dan de twee signaaldraden van dat shield om.

## Projectstructuur

```text
components/opentherm/       # herbruikbare protocolcomponent, kent geen pinnen
├── CMakeLists.txt
├── Kconfig                 # CONFIG_OT_LOG_ENTRIES
├── include/                # publieke headers
├── ot_proto.c              # frames, pariteit, f8.8, data-ID tabel
├── ot_phy.c                # RMT-zender + GPIO-ISR-ontvanger per poort
├── ot_gateway.c            # pass-through state machine + zelftest
├── ot_state.c              # laatst geziene waarde per data-ID
└── ot_log.c                # ringbuffer met recente frames

main/                       # de applicatie
├── main.c                  # entry point, opstartvolgorde, WiFi-callback
├── hardware.h              # alleen GPIO's
├── settings/               # NVS (namespace "otgw")
├── wifi/                   # wifi_manager, captive_portal, dns_hijack
├── time/                   # NTP + tijdzone
└── ota/                    # webinterface, REST API, WebSocket, OTA
```

De OpenTherm-laag is een zelfstandige component: pinnen en inversie komen via
`ot_gateway_config_t` binnen vanuit `main`. Daardoor is hij zonder wijziging herbruikbaar in een
volgend OpenTherm-project.

## Webinterface

| URL | Inhoud |
|---|---|
| `/` | statuspagina met live waarden en busstatistieken |
| `/monitor` | live framelijst, gedecodeerd |
| `/settings` | WiFi, signaalinversie, tapwaterdebiet opvragen, verbose logging, zelftest, fabrieksreset |
| `/update` | firmware uploaden |
| `/log.csv` | ringbuffer als CSV |
| `/api/status` | huidige status als JSON |
| `/api/log?since=<seq>` | frames vanaf volgnummer, incrementeel |
| `/api/settings` | GET/POST instellingen |
| `/api/selftest` | POST — loopback-zelftest |
| `/ws` | WebSocket, elke seconde de status |

## Tapwaterdebiet

Een thermostaat vraagt het tapwaterdebiet (data-ID 19) meestal niet op. Zet je op `/settings` *Zelf
bij de ketel opvragen* aan, dan doet de gateway dat zelf:

- De frames tussen thermostaat en ketel blijven ongewijzigd. De eigen vraag komt er los tussen,
  alleen direct na een afgeronde uitwisseling en als de thermostaat dan stil is.
- Hooguit elke 10 seconden, en elke 3 seconden zolang de ketel warm water maakt.
- Alleen lezen. Het antwoord gaat niet naar de thermostaat.
- Antwoordt de ketel drie keer `Unknown-DataId`, dan stopt het opvragen tot je de instelling opnieuw
  opslaat of herstart. Komt er drie keer geen antwoord, dan volgt elke 10 minuten een nieuwe poging.

Op `/monitor` staan deze frames als `G`. Een debiet ouder dan een minuut wordt niet meer getoond.

Of je ketel het debiet doorgeeft, hangt van het model af. Begint de thermostaat met deze instelling aan
communicatiefouten te geven, zet hem dan uit: een eigen vraag kan een verzoek van de thermostaat kort
ophouden.

## Bouwen

```bash
idf.py set-target esp32s3
```

Doe dit ook als je van een ander bord overstapt: het maakt `sdkconfig` opnieuw aan vanuit
`sdkconfig.defaults`, anders blijft de oude flashgrootte staan.

```bash
idf.py build
```

```bash
idf.py -p COM3 flash monitor
```

De USB-poort hangt rechtstreeks aan de ESP32-S3, zonder UART-chip. Verschijnt er geen COM-poort of
start het flashen niet, houd dan `Boot` ingedrukt, druk kort op `RST` en laat `Boot` los.

Vereist ESP-IDF v5.2 of hoger (ontwikkeld op v5.5.1).

## Eerste opstart

Bouw het stap voor stap op — dan weet je bij een probleem meteen waar het zit.

1. **WiFi.** Bij de allereerste start is er geen SSID: het apparaat opent een AP genaamd
   `OTGW-Setup`. Verbind ermee; de captive portal opent vanzelf op `http://192.168.4.1`.
2. **Zelftest, alleen de T7-S3.** Nog geen shields aansluiten. Verbind `OT_MASTER_OUT` (GPIO14)
   met `OT_SLAVE_IN` (GPIO18) met een draadje, ga naar `/settings` en druk op *Test uitvoeren*. Verwacht:
   `8/8 frames bit-identiek terugontvangen`. Faalt dit, dan zit het probleem in de firmware of de
   pinkeuze, niet in je bedrading. Ga pas verder als dit slaagt.
3. **Alleen het slave shield plus de thermostaat.** De ketel laat je nog met rust. De thermostaat
   gaat vanzelf zenden; op `/monitor` horen `T`-regels te verschijnen. De teller *timeouts ketel*
   loopt op — dat klopt, er is nog geen ketel. Dit valideert de hele slave-kant zonder dat je CV
   eraan hangt.
4. **Master shield plus ketel erbij.** Op `/monitor` wisselen `T` en `B` elkaar nu af, ongeveer
   één paar per seconde.
5. **Controleren.** Op `/` moeten vlamstatus, aanvoertemperatuur en modulatie overeenkomen met wat
   de ketel zelf toont. Draai de thermostaat op en neer en kijk of ID 1 (CV setpoint) meebeweegt.
6. **Statistieken.** Na een uur horen *timeouts*, *pariteitsfouten* en *framing errors* praktisch
   nul te zijn.

## Problemen oplossen

**Alleen framing errors, geen enkel frame.** Vrijwel zeker de signaalpolariteit. Zet op
`/settings` de inversie van de betreffende poort om en herstart. De standaardinstelling (alles
uit) komt overeen met de bewezen Arduino-library van Ihor Melnyk.

**Wel `T`-frames, geen `B`-frames.** De master-zijde ontvangt niets van de ketel: controleer de
bedrading van het master-shield en `OT_MASTER_IN`. De teller *timeouts ketel* loopt dan op.

**Losse pariteitsfouten tussendoor.** Ruis op de lijn. Die frames worden bewust niet doorgestuurd;
de thermostaat herhaalt zijn verzoek binnen een seconde.

**Thermostaat geeft communicatiefout.** Zet de gateway uit en verbind thermostaat en ketel weer
direct om te bevestigen dat de installatie zelf in orde is.

## Dank aan

- [Ihor Melnyk](https://ihormelnyk.com/opentherm_library) — OpenTherm Arduino-library; de
  bit-timing en signaalpolariteit in dit project zijn daarvan afgeleid.
- [DIYLESS](https://diyless.com) — de OpenTherm-adaptershields.

## Licentie

Copyright 2026 Jacco Bezemer. Uitgebracht onder de [Mozilla Public License 2.0](LICENSE).

De componenten in `managed_components/` (cJSON en mDNS) worden bij het bouwen opgehaald en houden hun
eigen licentie.

Gebruik op eigen risico: er is geen garantie, zie de licentietekst.
