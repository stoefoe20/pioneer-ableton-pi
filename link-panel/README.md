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

## 2. Gebruik de Pi als hotspot

Gebruik Raspberry Pi OS met NetworkManager 1.42 of nieuwer, een ingebouwde
wifi-interface `wlan0` en een ethernetpoort `eth0`. Voor de volledige bridge
geldt de bestaande eis van 32-bits Raspberry Pi OS (armhf). Installeer de
eerste keer met internet. Daarna heb je tijdens het spelen geen router of
internet nodig. Houd `192.168.77.0/24` vrij voor de hotspot.

Haal deze branch op in de bestaande projectmap op de Pi. Plan de installatie
buiten een set. De volledige installer herstart de bridge meteen.

```sh
git fetch origin
git switch feature/link-panel
git pull --ff-only
sudo ./install.sh --hotspot
```

Draait de nieuwe bridge met masterlock al? Gebruik dan in plaats van de
laatste regel `sudo ./link-panel/install.sh --hotspot`. Die opdracht laat de
bridge draaien. Zonder `--hotspot` blijft de normale installatie met een eigen
vertrouwd wifi-netwerk beschikbaar. Een bestaande hotspot blijft bij gewone
updates ingesteld.

De installer vraagt alleen om de landcode van de Pi als die nog ontbreekt.
Het wifi-wachtwoord wordt lokaal aangemaakt en blijft bij een update gelijk.
**Bewaar beide codes vóór de herstart**, ook als je nu via SSH werkt.

```sh
sudo cat /etc/link-bridge/wifi-password
sudo cat /var/lib/link-panel/key
```

1. Herstart de Pi met `sudo reboot`. De actuele SSH-sessie eindigt. De Pi
   kiest voortaan de hotspot op de ingebouwde wifi. Reken erop dat de Pi
   niet meer via je oude wifi-adres te bereiken is.
2. Verbind je telefoon met **LinkBridge** via het eerste wachtwoord. Laat IP
   op automatisch staan. Kies *verbonden blijven* als je telefoon meldt dat
   internet ontbreekt.
3. Open [het paneel](http://192.168.77.1:8080/) in de browser en voer de
   tweede code in. Bij **Ethernet** zie je het IPv4-adres van de Pi of de
   melding dat de kabel ontbreekt of de Pi nog op een adres wacht.
4. Controleer of de DJS en de Link-peers verschijnen. Koppel de telefoon
   los en test of de synchronisatie doorloopt.

### Wat er op de twee netwerken gebeurt

- De Pi geeft telefoons via DHCP een adres van `192.168.77.20` tot en met
  `192.168.77.80`, zonder gateway of DNS-server. De aparte dnsmasq-service
  start op het LinkBridge-profiel van `wlan0`. De Pi biedt op `eth0` geen
  DHCP-server aan. De installer maakt geen netwerkbrug of internetdeling aan.
- Op `eth0` vraagt de Pi een DHCP-adres aan. Zonder server kiest hij zelf een
  adres in `169.254.0.0/16` en blijft hij DHCP proberen. Vanaf NetworkManager
  1.52 gebruikt hij het lokale adres als terugval. Op oudere versies kan het
  naast het DHCP-adres blijven bestaan. Het paneel toont één IPv4-adres.
  Controleer ook de spelers als ze niet verschijnen. Ze moeten onderling
  bereikbare adressen op het bekabelde netwerk hebben.
- De profielen worden bij het opstarten in `/run/NetworkManager/system-connections`
  geplaatst met hoge prioriteit. Bestaande profielen blijven op schijf staan.
  De nftables-tabel `inet link_bridge` blokkeert doorsturen tussen beide
  poorten, toegang tot het paneel vanaf ethernet en specifiek DJ- en
  besturingsverkeer via de hotspot. Controleer bij een eigen firewall dat
  deze tabel blijft staan en wifi TCP 8080 en DHCP toestaat.
- Voor een offline installatie met `--hotspot --offline` moeten de pakketten
  `python3-aiohttp`, `dnsmasq-base`, `nftables` en `iw` al aanwezig zijn.
  De volledige installer vereist dan ook de geïnstalleerde Java en JAR.

### Aanpassen, controleren en terugzetten

Gebruik op de Pi `sudo ./link-panel/install.sh --set-password` en herstart
om het wifi-wachtwoord te veranderen. De installer vraagt het tweemaal.
De toegangscode voor het paneel blijft hetzelfde.

Controleer de Pi lokaal of via SSH. Als SSH al aanstaat, kun je hem op de
hotspot bereiken via `192.168.77.1`.

```sh
nmcli device status
ip -br -4 addr
sudo journalctl -b -u link-bridge-network -u link-bridge-dhcp -u link-panel -n 60
```

Terug naar je eigen netwerkprofielen kan met de volgende twee opdrachten.
De tijdelijke profielen en firewallregels verdwijnen bij de herstart.
Heeft je oude wifi geen geldig profiel meer, gebruik dan een lokaal scherm
met toetsenbord of een bekabelde verbinding. De codes blijven op de Pi staan.

```sh
sudo ./link-panel/install.sh --restore-network
sudo reboot
```

## 3. Werk de bridge en het paneel los bij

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
gebruik je bij een bestaand paneel de volgende opdrachten. Voor installatie
op je eigen privénetwerk moet `wlan0` al met die wifi verbonden zijn. Bij een eerste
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
er geen andere OSC-clients zijn.
Alleen de hotspotoptie voegt eigen firewallregels toe. De OSC-poort blijft
op het vertrouwde bekabelde netwerk bereikbaar.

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
