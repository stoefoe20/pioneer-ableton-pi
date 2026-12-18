# Link Bridge op je telefoon

De Pi blijft via ethernet synchroniseren. Een tweede service bedient Open Beat
Control (OBC) via lokale OSC-berichten. De browser mag dicht en de telefoon mag
van de wifi. De telefoon bepaalt de timing niet.

**Eerst proberen zonder installatie** · Open `link-panel/web/index.html` vanaf de
schijf van je computer. De demo simuleert een DJS-1000 en twee Link-peers. Er
wordt niets naar apparatuur gestuurd.

## 1. Sluit de set aan

Voorbeeld voor de X1850 PRIME met de Denons op audiokanalen 2 en 3. Behoud
bestaande Denon-poortnummers als je andere kanaal- of laagtoewijzingen gebruikt.

| X1850-poort | Ethernetkabel naar | Instelling |
|---|---|---|
| LINK 1 | Pioneer DJS-1000 | Speler 1, syncbron PRO DJ LINK, Sync aan |
| LINK 2 | Linker SC6000M PRIME | Ableton Link aan in Settings → Services → Sync |
| LINK 3 | Rechter SC6000M PRIME | Idem |
| LINK 4 | Eventueel laptop met Ableton Live | Link aan. Zonder laptop mag deze poort vrij blijven |
| PC | Raspberry Pi 4, standaard eth0 | Virtuele Pioneer-speler 4, Full Sync |

Het poortnummer van de X1850 is iets anders dan een Pioneer-spelernummer.
Houd Pioneer-nummer 4 vrij voor de Pi. De nummers van de Denon-decks vallen
buiten PRO DJ LINK. Sluit audio afzonderlijk aan op de mixer.

De X1850 verzorgt het netwerkverkeer. De Denons nemen rechtstreeks aan de
Ableton Link-sessie deel, ook zonder Live. De Pi koppelt die sessie aan PRO DJ
LINK voor de DJS. Link-deelnemers kunnen het tempo veranderen. Gebruik op de
DJS desgewenst **Utility → Playback Mode → Drum Machine** (firmware 1.20 of
hoger) om te voorkomen dat de sampler zelf master wordt.

De X1850 heeft vijf ethernetpoorten. De fabrikant garandeert deze combinatie
met Pioneer niet. Als de DJS of Pi geen verbinding krijgt, test ze eerst
samen op een losse unmanaged switch. Verbind die via één kabel met de PC-poort
van de X1850. Laat de Denons op hun genummerde poorten. Gebruik geen tweede
verbinding tussen de switches.

## 2. Kies een privénetwerk voor bediening

Gebruik een eigen, beveiligd wifi-netwerk voor de telefoon en `wlan0` van de
Pi. Houd dit gescheiden van de bekabelde apparatuur. Laat `eth0` op de
werkende DJ-configuratie staan. Wifi en ethernet moeten verschillende
IP-subnetten gebruiken. Een gedeelde zaal- of gastwifi is ongeschikt.
Controleer op de Pi met `ip -br -4 addr`. Zonder DHCP op het DJ-netwerk
kunnen de apparaten zichzelf een adres in 169.254.0.0/16 geven. Controleer
dan of eth0 ook zo'n adres heeft. De X1850 is geen DHCP-router.

Op Raspberry Pi OS met NetworkManager kun je met `sudo nmtui` een vertrouwde
wifi selecteren. Wissel van wifi via een console of een bekabelde SSH-sessie.
Via wifi kun je jezelf buitensluiten. De installer past geen netwerkprofielen aan.

<details>
<summary>Optioneel zonder router · De Pi als afzonderlijk wifi-toegangspunt</summary>

Gebruik dit alleen met NetworkManager en een correct ingesteld wifi-land.
Voer het uit buiten een set, met lokale of bekabelde toegang. Kies een subnet
dat nergens anders op de Pi gebruikt wordt. Download eerst de code en installeer
`python3-aiohttp` zolang de Pi internet heeft.

```sh
sudo nmcli connection add type wifi ifname wlan0 con-name link-panel-ap \
  ssid LinkPanel wifi.mode ap wifi-sec.key-mgmt wpa-psk \
  connection.autoconnect no ipv4.method manual ipv4.addresses 192.168.77.1/24 \
  ipv4.never-default yes ipv6.method disabled
sudo nmcli --ask connection up link-panel-ap
```

Kies bij de prompt een lang uniek wifi-wachtwoord. Dit profiel gebruikt geen
internetdeling en start geen DHCP-server. Verbind de telefoon met **LinkPanel**
en stel daarvoor handmatig IPv4 in op `192.168.77.2`, masker `255.255.255.0`
(prefix 24). Laat gateway en DNS leeg als dat kan. Blijf verbonden zonder
internet. Het paneel wordt bereikbaar op `http://192.168.77.1:8080/`.
De appcode is een andere code dan het wifi-wachtwoord.

Test eerst handmatig. Wil je dit bij het opstarten gebruiken, sla dan het
wachtwoord op in het beveiligde wifi-profiel via `sudo nmtui` en zet daar
automatisch verbinden aan. Controleer dat de Pi geen andere wifi kiest. Om
terug te gaan gebruik je `sudo nmcli connection down link-panel-ap` en selecteer
je het vorige netwerk. Controleer dat er geen routering tussen beide interfaces
is ingeschakeld.
</details>

## 3. Werk de bridge en het paneel bij

Voor de mastervergrendeling moet de **bridge** bijgewerkt zijn. Het paneel
is optioneel. Plan de update buiten een set, want de bridge herstart en de
synchronisatie valt even weg. Bewaar eigen aanpassingen aan de service.

Haal de branch op een computer met internet op en kopieer de projectmap
naar de offline Pi. Met internet kun je ook direct in de bestaande checkout
op de Pi de branch bijwerken.

```sh
git fetch origin
git switch feature/link-panel
git pull --ff-only
```

Voer vanuit de nieuwe projectmap op de Pi eerst de tests uit. De offline
update controleert de bestaande JAR van OBC 0.1.1 en gebruikt de aanwezige
Java-installatie. De installer vervangt de standaardservice. Controleer
met `systemctl cat beat-link-pi.service` of een eigen `ExecStart` de
opstartopties overschrijft. Voeg dan ook daar `--master-lock` toe.

```sh
java -cp /opt/beat-link-pi/open-beat-control.jar clojure.main test/bridge_start_test.clj &&
  sudo ./install.sh --offline
```

De vergrendeling werkt nu ook zonder wifi. Voor de bediening op je telefoon
gebruik je bij een bestaand paneel de volgende opdrachten. Bij een eerste
installatie zonder `python3-aiohttp` gebruik je met internet
`sudo ./link-panel/install.sh` zonder de optie `--offline`.

```sh
sudo ./link-panel/install.sh --offline
sudo cat /var/lib/link-panel/key
```

De installer gebruikt `python3-aiohttp` uit Raspberry Pi OS, installeert in
`/opt/link-panel` en start alleen `link-panel.service`. Open op je telefoon het
getoonde adres, bijvoorbeeld `http://192.168.77.1:8080/`. Voer de code in.
De Pi maakt die bij de eerste start aan. Je browser bewaart hem alleen in het
geheugen van het tabblad. Bij een nieuw wifi-adres start systemd het paneel
opnieuw. Kijk op de Pi met `ip -4 addr show wlan0` voor het nieuwe adres.

**Toegang** · De code beveiligt de API. Standaard HTTP is onversleuteld.
Gebruik uitsluitend een afgeschermd netwerk. Voor HTTPS zijn er de opties
`--cert` en `--private-key` voor een vertrouwd certificaat. Zet geen poorten
open naar buiten. De bestaande OSC-poort van OBC (UDP 17002) heeft geen
toegangscode. Sta in je firewall voor deze poort alleen loopback toe als
er geen andere OSC-clients zijn. Het paneel past de firewall niet aan.

| Handeling | Opdracht |
|---|---|
| Status en log | `sudo journalctl -u link-panel.service -b -n 40` |
| Alleen het paneel herstarten | `sudo systemctl restart link-panel.service` |
| Paneel uitschakelen | `sudo systemctl disable --now link-panel.service` |
| Bestaande bridge controleren | `systemctl status beat-link-pi.service` |

Voor een losse test zonder systemd, stop eerst eventuele andere paneelinstanties.
Start `python3 link-panel/panel.py --wifi wlan0` als gewone gebruiker. Handmatige
starts gebruiken `~/.config/link-panel/key` en tonen de code in de terminal.
Zonder netwerkoptie luistert het paneel alleen op 127.0.0.1. Gebruik
`python3 link-panel/panel.py --help` voor afwijkende poorten.

## 4. Test MASTER op de DJS-1000

Bij **Tempo master** staat de huidige master van PRO DJ LINK. **Pi · Ableton
Link** betekent dat de Pi de masterrol heeft. De deelnemers aan Ableton Link
kunnen nog steeds het tempo van hun sessie veranderen.

1. Zet Sync op de DJS aan en controleer of er minstens één Link-peer is.
   Bij **Masterlock aan** kun je het paneel sluiten. Druk tijdens een repetitie
   op MASTER op de DJS. Als de DJS de rol overneemt, wacht de Pi 600 ms en
   vraagt de rol terug. De Pi controleert elke 150 ms wie master is en doet
   maximaal drie pogingen met 1,5 seconde ertussen.
2. Controleer of de Pi weer master is. Luister naar het tempo en de eerste
   tel van de maat. Een korte overname kan hoorbaar zijn. Controleer ook
   de Sync-knop op de DJS. De Pi zet die niet automatisch aan.
3. Blijft de DJS master, controleer de netwerkkabel en de Link-peers. Na
   drie mislukte pogingen stopt de Pi met terugvragen. Kies **Pi master
   maken** om het opnieuw te proberen. Een verzonden verzoek telt pas als
   gelukt zodra de virtuele speler de masterrol meldt.
4. Wil je de DJS bewust master laten blijven, zet **Masterlock** uit en
   druk daarna op MASTER op de DJS. Met **Pi master maken** vraag je de rol
   eenmalig terug. De vergrendeling blijft dan uit. Een tweede druk op de
   fysieke MASTER-knop is geen betrouwbaar signaal voor de bridge.

De vergrendeling volgt bij elke start van de bridge de optie `--master-lock`
(standaard aan in de service). Een wijziging in het paneel geldt tot de
volgende start van de bridge. Opnieuw verbinden met het paneel wijzigt niets.
De Pi wacht met automatisch terugvragen als er geen andere Link-peer is
of de bridge nog niet in Full Sync staat. De oorspronkelijke masteraanvraag
bij het starten of opnieuw verbinden van de bridge blijft actief.
Bij een oude bridge of ontbrekende status zijn beide knoppen uitgeschakeld.

## 5. Stel de synchronisatie af

1. Begin met de bestaande bridge, zonder aanpassingen. Controleer in het paneel
   of OBC en Carabiner bereikbaar zijn en of er Link-peers zijn. Carabiner
   rapporteert een aantal, geen namen. Alleen Pioneer-spelers verschijnen
   bij PRO DJ LINK. Bij een ontbrekende syncstatus blijft de knop uitgeschakeld.
2. Gebruik een loop op 120 BPM met een duidelijk accent op de eerste tel.
   Laat ook de DJS een patroon met een herkenbare eerste tel afspelen. Luister
   apart naar tempo, samenvallende tikken en de eerste tel van de maat. De
   telweergave toont ontvangen spelerbeats met netwerkvertraging.
3. Kies **Maat** om ook de eerste tel in 4/4 uit te lijnen. Kies **Beat** om
   de maatpositie los te laten. Druk op **Toepassen**. Speel een patroon
   opnieuw in en controleer of de fysieke DJS de gewenste maatpositie volgt.
   Dit is afhankelijk van de speler en de start van het patroon.
4. Verander bij een constante tijdsafwijking alleen de latency. De bridge start
   standaard op 20 ms. Werk met stapjes van 1 ms en luister na iedere stap.
   De Denon-spelers hebben ook een eigen Link Offset. Verander slechts één
   instelling per test. Bij een verschuiving van een hele tel controleer je
   eerst de beatgrid en de start van de maat.
5. Test een tempowissel, een projectwissel op de DJS en minstens tien minuten
   doorlopend afspelen. Verbreek ook de wifi van de telefoon. De bridge moet
   doorlopen. Probeer de Sync-knop buiten een set. Het paneel vraagt bevestiging
   en wacht op de door OBC gerapporteerde spelerstatus. Sommige apparaten
   negeren externe opdrachten. Gebruik dan de knop op de DJS.

**Laatst verzonden** vermeldt uitsluitend opdrachten vanuit dit paneel.
OBC heeft voor `/set-carabiner` geen bevestiging en geen uitleesopdracht. Na
een herstart gelden de opstartopties van de bridge. Het paneel stuurt geen
opgeslagen voorkeuren tijdens het verbinden. **Herstel** wist de nog niet
verstuurde bewerking. Sync op de speler heeft een aparte bevestigingsknop.

## Optioneel minder achtergrondwerk op de Pi

De bestaande fix voor het starten van de virtuele speler blijft actief. De
nieuwe vlag `--sync-only` slaat de start van MetadataFinder, CrateDigger,
SignatureFinder en TimeFinder over. Kies dit alleen als je geen trackmetadata,
signaturen of precieze trackposities nodig hebt. De normale installatie en
de paneelinstaller zetten deze optie niet aan.

Test eerst de nieuwe Clojure-code in de hoofdmap met de reeds geïnstalleerde JAR.

```sh
java -cp /opt/beat-link-pi/open-beat-control.jar clojure.main test/bridge_start_test.clj
```

Plan het vervolg buiten een optreden. De hoofdinstaller **herstart de bridge**.
Installeer de nieuwe versie uit deze branch met `sudo ./install.sh`. Gebruik
vervolgens `sudo systemctl edit beat-link-pi.service` om voor de standaardsetup
de volgende regels toe te voegen. Neem aangepaste opstartopties over als
je die al had.

```ini
[Service]
ExecStart=
ExecStart=/usr/bin/java -Djava.awt.headless=true -cp /opt/beat-link-pi/open-beat-control.jar clojure.main /opt/beat-link-pi/start.clj --device-number 4 --bridge --ableton-master --master-lock --sync-only
```

Herstart met `sudo systemctl restart beat-link-pi.service`. Vergelijk
`systemctl show beat-link-pi.service -p CPUUsageNSec -p MemoryCurrent` voor en
na de wijziging, bij dezelfde set en na evenveel speeltijd. Meet ook de
uitlijning. Er is nog geen snelheidswinst op hardware gemeten. Voor een
rollback verwijder je de toegevoegde override via `systemctl edit` en herstart
je de bridge. Laat andere overrides intact.

## Techniek en tests

De webinterface gebruikt enkel `GET /api/status` en `POST /api/control` met
een Bearer-code. De POST accepteert `{"mode":"bar","latency":20}` (ook per
veld, `beat` of `bar`, 0–500 ms) of `{"player":1,"sync":true}` voor een
waargenomen speler 1–3. Stuur voor de masterrol een aparte opdracht met
`{"master_lock":true}`, `{"master_lock":false}` of `{"reclaim":true}`.
Het paneel leest de bevestigde status via `/pi/master`. Alleen de backend
kent OSC en Carabiner. Eén lokale
UDP-client gebruikt poort 17010, ontvangt op 17011 en deelt de status tussen
alle browsers. Eén lokale TCP-client leest Carabiner-status op poort 17000.

Let op de [OSC-handler van OBC 0.1.1](https://github.com/Deep-Symmetry/open-beat-control/blob/v0.1.1/src/open_beat_control/osc_server.clj#L495-L513).
Hij geeft het argument van `beat-align` rechtstreeks door aan
[set-sync-bars](https://github.com/Deep-Symmetry/beat-carabiner/blob/v0.2.3/src/beat_carabiner/core.clj#L165-L170).
In deze versie betekent OSC-waarde 1 dus **maat** en 0 **beat**. De
[OSC-handleiding](https://obc-guide.deepsymmetry.org/open-beat-control/0.1.1/Messages.html)
beschrijft het andersom. De CLI-optie `--beat-align` blijft beat-only.
Gebruik `--alignment guide` uitsluitend voor een aangepaste OSC-handler die
de handleiding volgt.

```sh
cd link-panel
python3 -m unittest discover -s tests -v
```

De tests gebruiken lokale HTTP-, UDP- en TCP-verbindingen met gesimuleerde
apparaten. Voor een ESP32-prototype kun je de statische interface en dit
API-contract behouden. De Java/Clojure-bridge en de Python-service vragen dan
een eigen vervanging. Test eerst Ableton Link, de virtuele Pioneer-master en
de stabiliteit van de downbeat over ethernet.

### Bronnen

- [X1850 PRIME, netwerkpoorten en laagtoewijzing, p. 5 en 9](https://cdn.inmusicbrands.com/denondj/X1850Prime/X1850%20PRIME%20-%20User%20Guide%20-%20v1.4.pdf)
- [SC6000M PRIME, Ableton Link en offset, p. 55](https://cdn.inmusicbrands.com/engine/54/SC6000%20PRIME%2C%20SC6000M%20PRIME%2C%20SC5000%20PRIME%2C%20SC5000M%20PRIME%20-%20User%20Guide%20-%20v5.4.0.pdf)
- [Pioneer over Drum Machine-modus](https://www.pioneerdj.com/nl/news/2022/cdj-3000-djs-1000-firmware-updates/)
- [Praktijkervaring met SC6000, X1850 en DJS-1000](https://community.enginedj.com/t/djs-1000-connected-to-sc6000/44484/8)
- [AlphaTheta over het afschermen van PRO DJ LINK](https://alphatheta.com/nl/information/important-notice-second-update-on-our-response-to-the-pro-dj-link-vulnerability/)
