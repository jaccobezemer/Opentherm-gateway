# OpenTherm Gateway

In-line OpenTherm-gateway op een **Seeed XIAO ESP32-S3** met ESP-IDF. Hangt tussen je
OpenTherm-thermostaat en je CV-ketel, geeft al het verkeer **ongewijzigd** door en laat je
meelezen via een webinterface.

## Functies

- **Monitor mode** — elk frame wordt byte-voor-byte doorgegeven. De thermostaat blijft volledig
  de baas over je CV; er wordt niets aangepast.
- **Live statuspagina** — vlam, CV, warm water, setpoint, aanvoer- en retourtemperatuur,
  modulatie, waterdruk, buitentemperatuur. Via WebSocket, elke seconde bijgewerkt.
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
| Seeed XIAO ESP32-S3 | 8 MB flash |
| DIYLess Master OpenTherm Shield | naar de **ketel** — de gateway doet zich voor als thermostaat |
| DIYLess Slave OpenTherm Shield | naar de **thermostaat** — de gateway doet zich voor als ketel |

De kit is verkrijgbaar als [ESP32/ESP8266 OpenTherm
Gateway](https://diyless.com/product/esp8266-opentherm-gateway). Die wordt geleverd met een WeMos
D1 mini expansion shield; met een XIAO draad je de vier signaallijnen los.

<img src="docs/xiao-esp32s3.jpg" alt="Seeed XIAO ESP32-S3 met losse WiFi-antenne" width="320">

De antenne moet je zelf op het U.FL-connectortje klikken — zonder antenne haalt het bord nauwelijks
bereik. Waar dat connectortje zit, en waar de RESET- en BOOT-knop zitten, staat in het
[aanduidingsschema](docs/xiao-esp32s3-aanduidingen.jpg).

> **Voed de shields met 3V3, niet met 5 V.** DIYLess schrijft: *"depending on your microcontroller
> you can power up it with 3.3v or 5v"*. De XIAO ESP32-S3 is niet 5V-tolerant — op 5 V zet de
> uitgang van het shield 5 V op een GPIO en is de XIAO waarschijnlijk stuk. Gebruik de 3V3-pin.

> **Het slave shield voedt je thermostaat niet.** Van de productpagina: *"Low power mode is
> supported only"*. De gateway wordt zelf uit de ESP gevoed en levert geen busvermogen. Een
> thermostaat die volledig op de bus teert komt niet op; een thermostaat met batterijen of eigen
> voeding wel.

> **Dit is per constructie een in-line apparaat.** Passief parallel meeluisteren kan niet —
> OpenTherm is punt-tot-punt, waarbij de master met spanning moduleert en de slave met stroom.
> Staat de gateway uit of herstart hij, dan ziet de thermostaat een timeout en valt de ketel terug
> op zijn eigen regeling. Houd tijdens het ontwikkelen de originele bedrading beschikbaar.

## GPIO-pinout

| Define | GPIO | XIAO-pin | Functie |
|---|---|---|---|
| `OT_MASTER_IN_GPIO` | 1 | D0 | antwoord van de ketel binnen |
| `OT_MASTER_OUT_GPIO` | 2 | D1 | verzoek naar de ketel uit |
| `OT_SLAVE_IN_GPIO` | 7 | D8 | verzoek van de thermostaat binnen |
| `OT_SLAVE_OUT_GPIO` | 8 | D9 | antwoord naar de thermostaat uit |
| `OT_DS18B20_GPIO` | 9 | D10 | optionele 1-Wire sensor (nog niet gebruikt) |

Niet gebruiken: GPIO3 (D2, strapping/JTAG), GPIO43/44 (D6/D7, UART-console), GPIO0 (BOOT).
GPIO5/6 (D4/D5) zijn vrijgehouden voor I2C.

Alle pinnen staan in [`main/hardware.h`](main/hardware.h).

![Pinout van de Seeed XIAO ESP32-S3: D0=GPIO1, D1=GPIO2, D8=GPIO7, D9=GPIO8, D6=GPIO43 (UART TX), D7=GPIO44 (UART RX)](docs/xiao-esp32s3-pinout.jpg)

Let op de nummering: de opdruk `D<n>` op het bord loopt **niet** gelijk met `GPIO<n>`. `D8` is
GPIO7 en `D9` is GPIO8, terwijl `D6` en `D7` juist GPIO43 en GPIO44 zijn — dat is de seriële
console. De voedingspinnen (5V, GND, 3V3) zitten rechtsboven, aan de kant van de USB-connector.

## Bedrading op breadboard

![Bedradingsschema: CV-ketel via het master shield en de thermostaat via het slave shield, beide naar de XIAO ESP32-S3](docs/bedrading.svg)

> **Pas op: twee verschillende "D"-nummeringen.** De opdruk op de shields verwijst naar de pinnen
> van de **WeMos D1 mini** waar ze normaal op stapelen. De pinnamen in de tabel hieronder zijn die
> van de **XIAO ESP32-S3**. `D6` op het shield is dus iets heel anders dan `D6` op de XIAO — die
> laatste is GPIO43, je UART TX, waar je vanaf moet blijven.

De richting staat op de print: bij elke signaalpad staat een pijl. **Pijl naar binnen** betekent
dat de microcontroller daar leest, **pijl naar buiten** dat hij daar stuurt.

| Opdruk op het shield | Pijl | XIAO-pin | GPIO | Define |
|---|---|---|---|---|
| Master · `D2` | in | D0 | 1 | `OT_MASTER_IN_GPIO` |
| Master · `D1` | uit | D1 | 2 | `OT_MASTER_OUT_GPIO` |
| Master · `VCC` / `GND` | — | 3V3 / GND | — | — |
| Master · `B1` / `B2` | — | — | — | naar de **ketel** |
| Slave · `D6` | in | D8 | 7 | `OT_SLAVE_IN_GPIO` |
| Slave · `D7` | uit | D9 | 8 | `OT_SLAVE_OUT_GPIO` |
| Slave · `VCC` / `GND` | — | 3V3 / GND | — | — |
| Slave · schroefklem | — | — | — | naar de **thermostaat** |

Dat de master-pad `D1` naar XIAO-pin `D1` gaat is toeval, geen naamovereenkomst.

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
| `/settings` | WiFi, signaalinversie, verbose logging, zelftest, fabrieksreset |
| `/update` | firmware uploaden |
| `/log.csv` | ringbuffer als CSV |
| `/api/status` | huidige status als JSON |
| `/api/log?since=<seq>` | frames vanaf volgnummer, incrementeel |
| `/api/settings` | GET/POST instellingen |
| `/api/selftest` | POST — loopback-zelftest |
| `/ws` | WebSocket, elke seconde de status |

## Bouwen

```bash
idf.py set-target esp32s3
```

```bash
idf.py build
```

```bash
idf.py -p COM3 flash monitor
```

Vereist ESP-IDF v5.2 of hoger (ontwikkeld op v5.5.1).

## Eerste opstart

Bouw het stap voor stap op — dan weet je bij een probleem meteen waar het zit.

1. **WiFi.** Bij de allereerste start is er geen SSID: het apparaat opent een AP genaamd
   `OTGW-Setup`. Verbind ermee; de captive portal opent vanzelf op `http://192.168.4.1`.
2. **Zelftest, alleen de XIAO.** Nog geen shields aansluiten. Verbind `OT_MASTER_OUT` (D1) met
   `OT_SLAVE_IN` (D8) met een draadje, ga naar `/settings` en druk op *Test uitvoeren*. Verwacht:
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
