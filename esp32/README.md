# Link Bridge voor ESP32

Dit prototype koppelt de Ableton Link-sessie van twee Denon SC6000M PRIME-spelers aan
één Pioneer DJS-1000. Ableton Link bepaalt het tempo en de maat. De ESP32 geeft ze door aan de DJS-1000 en verzorgt het webpaneel. Je kunt de
telefoon loskoppelen en hebt tijdens gebruik geen laptop of internet nodig.
De firmware gebruikt de C++-bibliotheek van Ableton en maakt de benodigde
PRO DJ LINK-berichten zelf.

**Test eerst buiten een optreden. Ontkoppel de Raspberry Pi voordat je de
ESP op de X1850 aansluit.** Beide gebruiken virtuele speler 4. Bij een
nummerconflict stopt de ESP de uitvoer. Los het conflict op en maak de
ethernetverbinding opnieuw of herstart de ESP.

## 1. Kies het juiste bord

| W5500-signaal | Waveshare ESP32-S3-ETH | ESP32-WROOM met losse W5500 | ESP32-WROOM op eigen print |
|---|---:|---:|---:|
| PlatformIO | `esp32s3` | `esp32` | **`esp32-pcb`** |
| MISO | GPIO12 | GPIO19 | GPIO19 |
| MOSI | GPIO11 | GPIO23 | GPIO23 |
| SCLK | GPIO13 | GPIO18 | GPIO18 |
| CS | GPIO14 | GPIO5 | **GPIO5** |
| RST | GPIO9 | GPIO26 | Geen GPIO |
| INT | GPIO10 | GPIO25 | Polling om de 5 ms |

Op de eigen print leest de ESP32 de W5500 periodiek uit. De W5500 moet na
inschakelen zelf uit reset komen. De driver voert een software-reset uit via
SPI zodra de chip reageert. De ESP32 stuurt hierbij GPIO25 en GPIO26 niet aan.
De W5500 heeft een interne pull-up op RSTn. Controleer bij problemen met
koud opstarten het resetcircuit en de voeding van de print.

De S3-configuratie volgt de [pintabel van Waveshare](https://docs.waveshare.com/ESP32-S3-ETH/Development-Environment-Setup-Arduino#10_eth_dhcp).
Bij een ander bord bepaal je de pinnen aan de hand van het schema en stel je
ze in via `idf.py menuconfig` onder **Link Bridge • W5500**. Een RJ45-aansluiting
zegt op zichzelf niets over de controller. Deze versie verwacht een W5500
op SPI. Sluit bij voorkeur ook interrupt en reset aan. Een LAN8720 of ander type vereist een
andere driver en aansluitingen. Gebruik bij een losse module 3,3 V-logica,
een gedeelde massa en de voeding volgens de documentatie van de module.

De drie profielen zijn voor dualcore chips met minimaal 4 MB flash. Er is
geen PSRAM vereist in de build. Controleer het vrije geheugen, de timing
en de netwerkstabiliteit op het juiste bord, ook als het paneel openstaat.

### Resultaat van de eerste build

[Build a23fc93](https://github.com/stoefoe20/pioneer-ableton-pi/actions/runs/50798630612)
is voor beide chips gecompileerd met ESP-IDF 5.5.2 en zonder PSRAM.
De onderstaande getallen komen uit de build en beschrijven uitsluitend
flashgebruik. De applicatiepartitie is op beide targets 1.536.000 bytes.

| Doel | Applicatie in bytes | Vrij in de partitie | Firmware met broncode |
|---|---:|---:|---|
| ESP32-S3 | 1.186.160 | 23% | [Download S3](https://github.com/stoefoe20/pioneer-ableton-pi/actions/runs/50798630612/artifacts/17436143304) |
| ESP32 | 1.192.416 | 22% | [Download ESP32](https://github.com/stoefoe20/pioneer-ableton-pi/actions/runs/50798630612/artifacts/17435982977) |

De ZIP-bestanden van deze build zijn tot 20 januari 2027 beschikbaar. De
chip-ID, GPIO-configuratie, checksums en het ingeschakelde AutoIP zijn in
beide downloads gecontroleerd. De eerste fysieke test staat nog open.

## 2. Zet de firmware op het bord

### Met PlatformIO in VS Code

De [PlatformIO-builds voor beide borden](https://github.com/stoefoe20/pioneer-ableton-pi/actions/runs/50820637179)
zijn getest met PlatformIO Core 6.2.0 en het platform Espressif 32 6.13.0
met ESP-IDF 5.5.3.

1. Installeer [PlatformIO IDE](https://marketplace.visualstudio.com/items?itemName=platformio.platformio-ide)
   en zorg dat het commando `git` beschikbaar is. Haal de volledige branch
   [feature/esp32](https://github.com/stoefoe20/pioneer-ableton-pi/tree/feature/esp32)
   op. Houd de mappen `esp32` en `link-panel` bij elkaar. De firmware gebruikt
   de stijl en opmaak in `link-panel/web` en het eigen script `esp32/panel.js`.
2. Open in VS Code via **File → Open Folder** de map **`esp32`** met
   [platformio.ini](platformio.ini). PlatformIO verzorgt de ESP-IDF-toolchain.
   Bij de eerste build is internet nodig voor de tools, Ableton Link en Asio.
   Het script haalt zelf de vaste versie van Link op. Je hoeft geen shellscript
   te starten of de webbestanden apart naar het bord te uploaden.
3. Kies onder **PlatformIO → Project Tasks** het profiel voor je bord.
   Gebruik **esp32s3** voor de Waveshare ESP32-S3-ETH,
   **esp32** voor de WROOM met CS op GPIO5 of **esp32-pcb** (standaard) voor de
   eigen print met CS op GPIO5 zonder RST- en INT-verbinding.
4. Kies **Build**. Controleer vóór het flashen of het bord en de GPIO's kloppen.
   Gebruik **Upload** op een testbord waarvan de huidige firmware overschreven
   mag worden. Open **Monitor** op 115200 baud en druk op RESET voor de
   wifi-gegevens en de toegangscode. Ga verder met stap 3.

Dezelfde stappen kunnen vanuit de PlatformIO-terminal in de map `esp32`.
Deze opdrachten zijn voor de eigen print. Kies voor een ander bord het bijbehorende profiel.

```sh
pio run -e esp32-pcb
pio run -e esp32-pcb -t upload
pio device monitor -e esp32-pcb
```

Voor andere GPIO's gebruik je vóór de build `pio run -e esp32-pcb -t menuconfig`
en **Link Bridge • W5500**. Elk profiel heeft zijn eigen lokale
`sdkconfig.esp32s3`, `sdkconfig.esp32` of `sdkconfig.esp32-pcb`. Laat de grote applicatiepartitie
en het 4 MB-flashprofiel intact. De bestanden onder `.pio/build` zijn voor
PlatformIO. Gebruik voor handmatig flashen op offset 0 alleen de samengevoegde
images uit de volgende paragraaf.

### Controleer de W5500 zonder netwerkkabel

Gebruik de GPIO-nummers uit de tabel. CS heet op sommige modules
SCS of SS. Controleer de verbindingen met de voeding uit. Houd de draden kort.
Verbind de massa's en controleer de toegestane voedingsspanning van je module.

Druk na het uploaden op RESET van de ESP32. Op de eigen print verwacht je deze regels.

```text
W5500 esp32 SPI=5 MHz MISO=19 MOSI=23 SCLK=18 CS=5 RST=-1 INT=-1
W5500 VERSIONR=0x04 (8/8), SPI OK
W5500 polling every 5 ms (no INT)
W5500 driver started
```

- De eerste regel toont de effectieve configuratie. De WROOM begint op
  5 MHz. De Waveshare S3 gebruikt 20 MHz.
- De test leest het [versieregister van de W5500](https://docs.wiznet.io/img/products/w5500/W5500_ds_v110e.pdf)
  acht keer. Elke waarde hoort `0x04` te zijn. Controleer bij `0xff`,
  `0x00` of een wisselende waarde de voeding, GND, CS, MISO, MOSI, SCLK en
  RST. De waarde alleen bepaalt de oorzaak niet.
  Na een mislukte test blijft wifi beschikbaar en stopt de ethernetstart.
- Bij `driver started` mag de ethernetkabel nog los zijn. Sluit daarna de
  kabel aan. Verwacht `Ethernet link up` en later het IPv4-adres. Zie je
  daarna `issue RECV command failed`, noteer de **eerste** fout en de
  voorgaande W5500-regels. Laat `Password` en `Code` weg bij het delen.

Gebruik `pio run -e esp32-pcb -t menuconfig` onder **Link Bridge • W5500**
voor afwijkende GPIO's of een lagere SPI-klok. Ontbreekt de INT-draad,
stel dan **Interrupt** in op `-1`. De driver controleert de chip dan elke
5 ms. Kies **Reset** `-1` alleen als de module zelf voor een correcte
reset zorgt. Sla op, upload opnieuw en start de monitor.

### Met een kant-en-klare build

De standaard ESP-IDF-artifacts gebruiken RST en INT. Gebruik voor de eigen
print zonder RST en INT het profiel **esp32-pcb** in PlatformIO. Controleer bij
oudere builds altijd de GPIO's in de bijbehorende broncode.

Open [GitHub Actions](https://github.com/stoefoe20/pioneer-ableton-pi/actions?query=branch%3Afeature%2Fesp32)
en kies een geslaagde firmwarebuild. Log in op GitHub om de artifacts te
downloaden. Pak het juiste ZIP-bestand uit. De bundel bevat een samengevoegde
flashimage, de broncode en SHA-256-controlesommen. De artifacts verlopen na
30 dagen. Je kunt de firmware ook zelf bouwen.

| Bord | Artifact | Flashimage |
|---|---|---|
| Waveshare ESP32-S3-ETH | `link-bridge-esp32s3-w5500` | `link-bridge-esp32s3.bin` |
| Klassieke ESP32 met de tabel hierboven | `link-bridge-esp32-w5500` | `link-bridge-esp32.bin` |

Gebruik een testbord. Flashen overschrijft de bestaande firmware en kan
instellingen wissen. Maak eerst een back-up als je deze nog nodig hebt.
Vervang `COM4` door je eigen poort, bijvoorbeeld `/dev/ttyACM0` of
`/dev/ttyUSB0`. Voer met [esptool 5](https://docs.espressif.com/projects/esptool/en/latest/esp32/esptool/basic-commands.html)
in de uitgepakte map alleen de opdracht voor jouw bord uit.

**ESP32-S3**

```sh
python -m esptool --chip esp32s3 --port COM4 write-flash 0x0 link-bridge-esp32s3.bin
```

**Klassieke ESP32**

```sh
python -m esptool --chip esp32 --port COM4 write-flash 0x0 link-bridge-esp32.bin
```

De [samengevoegde images](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-guides/tools/idf-py.html)
beginnen op offset 0. Het losse bestand `build/link_bridge.bin` uit een lokale
compilatie bevat alleen de applicatie en heeft een andere offset.

### Zelf bouwen met ESP-IDF

Gebruik Git en de [ESP-IDF 5.5.2-omgeving](https://docs.espressif.com/projects/esp-idf/en/v5.5.2/esp32s3/get-started/index.html).
De eerste build heeft internet nodig voor Link en Asio. De Raspberry Pi-installer
is hier niet nodig. Voer in de ESP-IDF-shell uit en vervang `esp32s3` door
`esp32` voor de klassieke variant.

```sh
git clone --branch feature/esp32 https://github.com/stoefoe20/pioneer-ableton-pi.git
cd pioneer-ableton-pi/esp32
sh prepare.sh
idf.py set-target esp32s3
idf.py menuconfig
idf.py build size
idf.py -p COM4 flash monitor
```

Met Windows zonder sh kun je in de map `esp32` de stap `sh prepare.sh`
vervangen door `git clone --depth 1 --branch Link-3.1.5 https://github.com/Ableton/link.git vendor/link`.
Controleer dat `git -C vendor/link rev-parse HEAD` gelijk is aan
`45931b8bd2a7066f1950f2a0beab81a0c51f28fe`. Werk je vanuit het bijgeleverde
`source.tar.gz`, dan staan de headers, dependencies en het doelprofiel er
al in. Start dan in de uitgepakte map `esp32` met `idf.py build size`.

## 3. Verbind de telefoon en de spelers

1. Open de seriële monitor op **115200 baud** en druk op RESET. Bij de start
   verschijnen de netwerknaam, het wifi-wachtwoord en een aparte paneelcode.
   De ESP genereert beide lokaal en bewaart ze in NVS. Houd seriële logs privé.
2. Verbind je telefoon met **LinkBridge-XXXX** en kies verbonden blijven
   zonder internet. Je telefoon krijgt via DHCP een adres op het wifi-netwerk.
   Open [http://192.168.77.1/](http://192.168.77.1/) en voer de paneelcode in.
   Gebruik alleen eigen apparaten op dit netwerk. Het paneel gebruikt HTTP.
3. Haal de Pi van de DJ-switch. Laat de Denons op hun bestaande genummerde
   X1850-poorten en zet Ableton Link aan op beide spelers. Verbind de
   DJS-1000 met een vrije LINK-poort en de W5500 met de PC-poort.
4. Stel de DJS-1000 in als speler **1**, met **PRO DJ LINK** als syncbron.
   Zet SYNC aan en houd MASTER uit. Houd speler **4** vrij. De ESP wacht eerst op herkenbare
   DJS-pakketten en minstens één andere Link-deelnemer.
5. Ethernet gebruikt DHCP met automatische IPv4-link-local als terugval.
   Zonder router horen de apparaten op hetzelfde lokale netwerk te zitten,
   meestal met adressen in `169.254.0.0/16`. De ESP draait uitsluitend op
   zijn wifi een DHCP-server. Er is geen routering tussen wifi en de DJ-switch.
   Gebruik op ethernet een ander subnet dan `192.168.77.0/24`.
6. Controleer **DJ-netwerk**, het aantal Link-peers en **Beats verzonden**.
   Bij een onduidelijk probleem met de mixer kun je alle vier de apparaten
   tijdelijk op een losse unmanaged switch testen.

### Controleer de richting van de synchronisatie

De tel bovenaan komt rechtstreeks uit Ableton Link. De ESP32 gebruikt dezelfde
tijdlijn voor zijn PRO DJ LINK-berichten en past de ingestelde compensatie
alleen op de uitvoer toe. Controleer drie dingen afzonderlijk.

1. De vier tellen onder **Ableton Link** lopen ook als de DJS nog uitstaat.
2. Bij een herkende DJS-1000 en een geldige Link-sessie meldt de ESP zich
   aan als speler 4. Bij **Beatuitvoer · Actief** loopt **Beats verzonden**
   op, bij 120 BPM ongeveer tien per vijf seconden. De teller meet lokaal
   verzonden UDP-berichten. Ontvangst op de DJS kun je hiermee niet bewijzen.
3. **Sync aan** betekent dat de DJS dit zelf meldt. **Sync —** betekent dat
   recente terugmelding ontbreekt. De ESP kan dan gewoon beats versturen.
   **Beats van DJS** en de BPM naast de DJS zijn alleen ter controle.
   Geen van beide bepaalt het tempo of de maat van de ESP.

Bij de eerste aanmelding en als een Sync-bevestiging uitblijft, vraagt de ESP als master
maximaal drie keer om Sync aan te zetten. Dit kan het afspeeltempo op de
DJS veranderen. Test eerst met de uitgangen dicht. Blijft de bevestiging
uit, controleer de knop SYNC en de syncbron op de DJS. Met **Sync opnieuw
aanvragen** start je handmatig een nieuwe reeks.

### Alleen met twee Denons testen

Zet Ableton Link op beide SC6000M's aan en controleer of ze elkaar zien.
Laat de Pi losgekoppeld. De ESP kan al meedoen aan Link zonder laptop of
DJS-1000. Gebruik de hotspot uitsluitend voor de bediening. Bij een gedeelde
sessie verwacht je **2 peers** op de ESP en het gezamenlijke tempo. Verander
het tempo op een speler en controleer of het paneel volgt. De Denons tellen
als Link-deelnemers. De lijst met PRO DJ LINK-spelers is voor de DJS-1000.
Zonder DJS blijven de Pioneer-masterstatus en de verzonden beats op nul.

De seriële monitor meldt na de ethernetstart het IP-adres en masker.
Bijvoorbeeld `169.254.8.202` met `255.255.0.0` kan een speler op
`169.254.40.10` bereiken. De firmware gebruikt het werkelijke masker, ook
bij DHCP. De oude build van Link 3.1.5 veronderstelde altijd een /24 en
negeerde daardoor berichten van apparaten met een ander derde getal.

**Link-berichten** toont ontvangen en verzonden ontdekkingsberichten sinds
het activeren van het ethernetadres. De seriële monitor toont elke vijf
seconden dezelfde tellers plus informatie over PRO DJ LINK. Kijk of de waarden oplopen.

| Monitor | Betekenis en controle |
|---|---|
| `linkTx=0` | Nog geen Link-bericht verzonden. Controleer het ethernetadres en `linkErrors`. |
| `linkTx` loopt op, `linkRx=0` | Geen bruikbaar antwoord. Controleer of Link op de spelers actief is en de switch multicast naar 224.76.78.75 op UDP 20808 doorlaat. |
| `offSubnet` loopt op | Er komen berichten uit een ander subnet. Vergelijk de adressen en maskers van ESP en spelers. |
| `linkRx` loopt op, `peers=0` | De ESP hoort Link-verkeer, maar heeft nog geen gedeelde sessie. Controleer of de apparaten elkaar ook rechtstreeks kunnen bereiken. |
| `djs=0` | Controleer de verbinding, de modelnaam en spelernummer 1. |
| `master=1`, `beats` loopt op | De ESP stuurt Link-beats uit. Bij 120 BPM verwacht je ongeveer twee berichten per seconde. |
| `statusTx` loopt op, `udp50002=0` | De ESP verzendt status, maar ontvangt geen herkenbare PRO DJ LINK-updates van de DJS op UDP 50002. |
| `udp50002` loopt op, `statusRx=0` | Wel updates van de DJS, nog geen herkend spelerstatusbericht. |
| `sync=-1 / 0 / 1` | Geen recente status / Sync uit / Sync aan. De feedback verloopt na 1,5 seconde. |
| `beatRx=0` | Geen beatberichten van de DJS. Deze zijn niet nodig voor de Link-klok. |
| `lenDiff` | Geaccepteerde berichten met een afwijkende lengtevermelding. |
| `linkErrors` loopt op | Het verzenden van Link-berichten mislukt. De afzonderlijke teller `errors` geldt voor PRO DJ LINK. |

Bij nul peers toont de browser geen tempo. De interne startwaarde van
120 BPM zegt niets over het tempo op de spelers. Deel voor diagnose de
ethernetregel en drie opeenvolgende regels met `peers=`. Laat de regels
met het wifi-wachtwoord en de paneelcode weg.

## 4. Controleer de muziek

- Speel een loop op 120 BPM met een duidelijk accent op de eerste tel.
  Start op de DJS een patroon met een ander herkenbaar accent. Controleer
  de eerste tel op gehoor. Het webpaneel ververst de status enkele keren
  per seconde en is geen meetinstrument voor audiotiming.
- De uitlijning staat vast op **Maat** met vier tellen per maat. Alleen de
  Link-sessie bepaalt tempo en fase. De ESP schrijft geen tempo terug.
- **Latencycompensatie** verstuurt beats eerder. Begin bij 20 ms en verander
  één instelling tegelijk. Een wijziging van tempo of compensatie
  kan een tel overslaan. Werk eerst met kleine stappen.
- Test 120 → 128 BPM. Controleer opnieuw de downbeat. Verbreek de wifi,
  verbind opnieuw en kijk of het aantal verzonden beats blijft oplopen.
  Vergelijk minimaal tien minuten met en zonder telefoon. Noteer het laagste
  vrije geheugen uit de seriële log en luister of de timing verandert.
- De masterrol is vergrendeld. De ESP geeft de rol niet vrijwillig af.
  Meldt de DJS zichzelf toch als master, dan pauzeert de beatuitvoer om twee
  masters te voorkomen. De ESP vraagt de rol terug met drie pogingen, telkens
  1,5 seconde uit elkaar. Na tien seconden probeert hij het opnieuw. Je kunt
  ook **Master terugvragen** gebruiken. Bij uitblijvende overdracht controleer
  je op de DJS of MASTER uit staat. Als de DJS vijf seconden lang geen
  aanmeldingen meer stuurt, stopt de ESP de uitvoer.
- Zet Link op alle deelnemers uit. Na detectie van het verlies stopt de ESP
  met verzenden. Test ook het loshalen van de kabel en het opnieuw aanmelden.
  Voor terugkeer naar de Pi koppel je eerst de ESP los.

## Afbakening en tests

Deze eerste firmware ondersteunt één DJS-1000 op 1, virtuele speler 4, een
vierkwartsmaat en 20–300 BPM. De virtuele speler zendt een doorlopende
beatgrid zodra hij master is. Transport, audio, trackmetadata en quantisatie
van individuele samples blijven bij de spelers. De masterstatus beschrijft
de lokale protocolstatus. Controleer op de DJS of Sync en de downbeat volgen.
Paneelinstellingen blijven actief zolang de ESP aanstaat. Het wifi-wachtwoord
en de paneelcode blijven ook na herstart behouden.

De tests voeren het ingebouwde paneel in Chrome uit met gesimuleerde gegevens.
De hosttests simuleren een DJS zonder status- of beatberichten, verlies en
herstel van de masterrol, onvolledige pakketten, botsende spelernummers en vier tijdlijnen van tien minuten.
GitHub Actions controleert ook of de Beat Link-decoder uit OBC 0.1.1
de berichten correct leest. Dit toetst de berichtinhoud. Ethernetvertraging,
geheugen onder belasting en muzikale timing vereisen fysieke apparatuur.

```sh
g++ -std=c++17 -I main -Wall -Wextra -Werror test/bridge.cpp -o /tmp/test-bridge
/tmp/test-bridge
g++ -std=c++17 -I main/ethernet -Wall -Wextra -Werror test/discovery.cpp -o /tmp/test-discovery
/tmp/test-discovery
```

### Bouwstenen

- [Ableton Link 3.1.5](https://github.com/Ableton/link/tree/Link-3.1.5) met
  de ethernetselectie in `main/ethernet`. Het script `prepare.py` maakt in
  `vendor/bridge` een aangepaste kopie van `UdpMessenger.hpp` voor de
  subnetcontrole en berichtentellers. De vastgezette broncode in
  `vendor/link` blijft ongewijzigd. GitHub Actions gebruikt dezelfde kopie
  voor twee Link-processen op een geïsoleerd virtueel ethernetnetwerk.
  Zie de [licentie van Ableton](https://github.com/Ableton/link/blob/Link-3.1.5/LICENSE.md).
  De nieuwe firmwarecode in deze map gebruikt GPL-2.0-or-later.
- [ESP-IDF W5500](https://docs.espressif.com/projects/esp-idf/en/v5.5.2/esp32s3/api-reference/network/esp_eth.html)
  en [Asio voor ESP-IDF](https://components.espressif.com/components/espressif/asio).
- Deep Symmetry beschrijft [aanmelding](https://djl-analysis.deepsymmetry.org/djl-analysis/startup.html),
  [status](https://djl-analysis.deepsymmetry.org/djl-analysis/vcdj.html),
  [beats](https://djl-analysis.deepsymmetry.org/djl-analysis/beats.html)
  en [masteroverdracht](https://djl-analysis.deepsymmetry.org/djl-analysis/sync.html).
  Deze protocolbeschrijving is gebaseerd op waarnemingen. De firmware is
  experimenteel en heeft geen apparaatcertificering.
