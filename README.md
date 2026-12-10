# T-Display environmental logger

Firmware pro **původní TTGO T-Display** (ESP32, ST7789 240 × 135) a **LilyGO T-Display S3** (ESP32-S3, ST7789 320 × 170). Automaticky rozpozná jedno připojené čidlo BME280, BMP085/BMP180 nebo SHT40.

Měří standardně jednou za minutu, ukládá historii do interní flash a mezi měřeními používá deep sleep. Displej se při časovaném probuzení neinicializuje. Při externím napájení lze zpřístupnit web, CSV, konfiguraci a OTA.

## Stav

Verze **0.7.0** přidává lokální PC klient pro USB export historie, import aktivit Garmin z GPX/TCX a report s mapou a grafy. Viz [spuštění klienta](pc-client/README.md).

Verze **0.6.0** přidává cílovou desku LilyGO T-Display S3 a SHT40. SHT40 ukládá teplotu a vlhkost, tlak je v CSV prázdný a ve webovém API má hodnotu `null`.

Verze **0.5.0** přidala pět Wi-Fi sítí v daném pořadí, samostatnou záložku Wi-Fi se skenem a jednorázovou synchronizaci NTP po resetu na baterii. Varianta `ttgo-t-display-usb-sense` používá dělič VBUS na pinu **33**. Uživatel ověřil 2,42 V při USB a 0,12 V pouze na akumulátoru. Servis se zapíná automaticky na USB; po úvodním pokusu o NTP se na baterii Wi-Fi vypne a mezi měřeními se používá deep sleep.

Verze **0.4.2** přidala na displeji symbol ° k teplotám a menším písmem min/max teploty, vlhkosti a tlaku z dochovaných platných vzorků aktuální relace. BMP vlhkost nezobrazuje. Reset založí novou relaci; deep sleep ji zachová. Čerstvé neuložené měření na displeji do těchto historických min/max nevstupuje.

Implementace 0.4.1: všechny tři varianty se sestavují. Hostitelské testy ověřují skutečné hodiny, úložiště, omezený HTTP parser, tlakové grafy a samostatné webové stránky. Na COM14 prošly BMP085/BMP180, ukládání bez UTC i se synchronizací, skutečný deep sleep (0/60/120 s), úspěšná a přerušená OTA, odmítnutí nesprávného obrazu a návrat po neúspěšném prvním startu. **Funkční BME280, odběry, odpojení USB během OTA a 72hodinový bateriový test zbývají ověřit. Výdrž není změřená.**

Nová implementace je ve větvi `main`. Původní funkční příklad zachovává lokální tag `baseline-working-20261104`; zdrojový ZIP, referenční firmware a úplná 4MB záloha původní desky jsou v lokální ignorované složce `work/baseline/`. Zachována je konfigurace displeje; DHT22, externí baterie a původní obrazovky byly nahrazeny.

Noční USB test 0.4.1 trval 5 h 28 min: 328 nových záznamů po 60 s, bez restartu či chyby ukládání, se stabilní pamětí. Jeden z 1678 HTTP požadavků měl přechodný timeout bez dopadu na měření. Podrobnosti a omezení jsou v [záznamu ověření](docs/VALIDATION.md).

## Zapojení

Displej k sobě, USB dole. Použité popisky přímo na desce:

| T-Display | BME280 |
|---|---|
| `3V` | VCC / VIN |
| `G` | GND |
| `21` | SDA / SDI |
| `22` | SCL / SCK |

Šestipinový modul: CS / CSB na `3V`, SDO na `G` (adresa 0x76). Firmware zkouší i 0x77 a kontroluje BME280; BMP280 neumí vlhkost. Modul s LED nebo neúsporným regulátorem může zhoršit výdrž. Čidlo umísti mimo teplo desky a nabíjení.

### Podporovaná čidla

| Čidlo | ID / adresa | Měření |
|---|---|---|
| BME280 | ID 0x60, 0x76 nebo 0x77 | Teplota, tlak a vlhkost; forced mode x1 |
| BMP085/BMP180 | ID 0x55, 0x77 | Teplota a tlak; ultra low power, bez vlhkosti |

BMP085 a BMP180 nelze tímto společným ID rozlišit, proto je označení `BMP085/180`. Zapojení používá stejné 3V/G/21/22. Čidlo se nevybírá ručně. BMP280 s ID 0x58 zatím podporovaný není.

U BMP je vlhkost na displeji `RH: n/a`, na webu `Neměří` a v JSON `null` při `has_humidity=false`. Platné teploty a tlaky se normálně ukládají. Na displeji je druhým grafem tlak. Na webu lze vybrat teplotu, tlak nebo vlhkost; chybějící vlhkost má mezeru, případně zprávu bez dat. Historické BME hodnoty vlhkosti zůstávají dostupné. CSV nechává pole vlhkosti prázdné a přidává `humidity_available` a `sensor_type`.

Volitelná detekce externího napájení:

```text
skutečné USB VBUS --- 100 kOhm ---+--- pin 33
                                |
                             100 kOhm
                                |
USB GND ------------------------+--- G
```

**VBUS není vývod `5V` na T-Display.** Ten je součástí společné napájecí větve. Použij skutečné VBUS z průchozího USB adaptéru nebo ověřený bod na své revizi desky. ESP32 se nesmí připojit přímo na 5 V. Vstup tohoto děliče patří na VBUS, nikoli VBAT.

Akumulátor: 1S LiPo přes konektor desky s ověřenou polaritou. Pravé tlačítko používá GPIO35 a fyzický pull-up desky; GPIO35 nemá interní pull-up. Levé tlačítko je GPIO0 (boot strap).

## Varianty sestavení

| PlatformIO environment | Použití |
|---|---|
| `ttgo-t-display` | Bez detekčního děliče. Bateriový logger; Wi-Fi vypnutá i při USB. Nezapojený pin 33 nespouští servis. |
| `ttgo-t-display-usb-sense` | Finální varianta po zapojení VBUS děliče. Automatický servis na USB, úsporný logger na baterii. |
| `ttgo-t-display-service` | **Zkoušení před pájením.** Trvale zapnutý servis a Wi-Fi; předpokládá externí napájení. Nepoužívat pro měření výdrže ani ponechání na baterii. |
| `lilygo-t-display-s3` | S3 s paralelním displejem, čtyřpinovým konektorem JST-SH (SDA GPIO43, SCL GPIO44), bateriovým ADC GPIO4 a servisním režimem při připojení k USB hostiteli. Samostatná USB nabíječka bez dat sama servis nezapne. |

## První sestavení a nahrání

Použij PlatformIO Core. Cílovou desku vyber před sestavením přes `-e` nebo nastav `default_envs` v `platformio.ini`. Původní ESP32 běží na 80 MHz, S3 na 240 MHz. Ve [schématu S3](https://github.com/Xinyuan-LilyGO/T-Display-S3/blob/main/schematic/T_Display_S3.pdf) vede čtyřpinový konektor na signály U0TXD/U0RXD, které firmware používá pro I²C. Sériová diagnostika zůstává na nativním USB.

```sh
# Nyní, před pájením, na USB
pio run -e ttgo-t-display-service
pio run -e ttgo-t-display-service -t upload
pio device monitor -b 115200

# Po osazení BME280 a detekce VBUS
pio run -e ttgo-t-display-usb-sense -t upload

# LilyGO T-Display S3, port uprav podle svého systému
pio run -e lilygo-t-display-s3 -t upload --upload-port COM7
```

První nahrání nové verze musí proběhnout **přes USB**, protože zavádí novou tabulku oddílů a bootloader. OTA mění pouze aplikaci. Přechod mezi variantami zapojení proveď také přes USB; web OTA odmítne jinou variantu. Od 0.4.3 značka USB varianty obsahuje také `SENSE=33`; starší USB obrazy pro pin 32 nejsou kompatibilní pro OTA a změna zapojení vyžaduje USB nahrání.

**Přechod z 0.2.x na 0.3.0 také proveď přes USB.** Nové záznamy používají schéma v2 a značku kompatibility `RECORD=2`; starý OTA server správně tento obraz odmítne. Velikost záznamu i tabulka oddílů zůstávají stejné, uložená historie a konfigurace se nemažou. Firmware od 0.3.0 čte v1 i v2; aktualizace 0.3.0 → 0.4.0 formát ani oddíly nemění. Downgrade na 0.2.x neumí v2 číst a starý firmware odmítne za takovou historií zapisovat. Při zkušebním startu OTA se nové záznamy zapisují až po potvrzení zdravého startu, aby předchozí verze mohla provést časný rollback.

Historie má 1216 KiB; oba OTA oddíly mají po 1408 KiB. LittleFS se automaticky inicializuje pouze tehdy, když je celý jeho oddíl prázdný (0xFF). Při poškození nebo nekompatibilních starších datech se **neformátuje**. Chyba je vidět jako `Log ERROR` a na webu. Před případnou ruční obnovou zálohuj flash.

Nepoužívej `uploadfs` pro běžnou aktualizaci: souborový oddíl obsahuje historii. Web je zabudovaný ve firmwaru.

## Ovládání

- Pravé tlačítko probudí a zobrazí čerstvé hodnoty. Další stisky přepínají hodnoty a dva grafy posledních 8 hodin.
- Levé tlačítko přepíná stav zařízení (napájení, relace, další měření, poslední zápis, čas) a servisní informace (síť, adresa a heslo). Pravé vrátí hodnoty.
- Po 15 s od posledního stisku displej zhasne. Na baterii následuje deep sleep, na USB web běží dál.
- Časovač změří, uloží a opět uspí zařízení bez rozsvícení.
- Držené pravé tlačítko nevyvolává okamžitou smyčku probouzení: dokud je držené, používá se pouze krátký časovač.

Ve finální variantě se připojení USB pozná při nejbližším měřicím probuzení, obvykle do minuty; tlačítkem dříve. Při nízké baterii se kontrola prodlužuje na 15 minut.

## Web

Při prvním servisu vznikne síť `tdisplay-xxxxxx`. Náhodné heslo se uloží do NVS. **Heslo AP i webu ukáže servisní obrazovka levého tlačítka**, webový uživatel je `admin`. Adresa AP je standardně `http://192.168.4.1`; řiď se displejem.

Po nastavení domácí Wi-Fi se zařízení připojí k ní. Pokud připojení do 15 s nevyjde nebo síť později vypadne, vytvoří záložní AP. mDNS v LAN: `tdisplay-xxxxxx.local`. Aktivované záložní AP zůstává až do restartu nebo odpojení USB. V servisu je uspávání rádia Wi-Fi vypnuté kvůli odezvě HTTP/OTA; na baterii se Wi-Fi vypne úplně.

Navigace obsahuje samostatné stránky, každá má vlastní URL a načte se ze zařízení:

| Záložka | URL | Obsah |
|---|---|---|
| Přehled | `/` | Aktuální hodnoty a základní stav |
| Historie | `/history` | Teplota / tlak / vlhkost, min/max, 8 h / 24 h / 7 dní / 30 dní; výběr relace a CSV |
| Zařízení | `/device` | Napájení, senzor, další měření, poslední zápis, počet a rozsah záznamů, úložiště, běh a rezerva paměti |
| Wi-Fi | `/wifi` | Pět sítí v pořadí, ruční/skryté SSID, Scan a výběr z dropdown menu |
| Nastavení | `/settings` | Měření, displej, přístup, import/export bez hesel a restart |
| Čas | `/time` | Stav UTC, NTP, nastavení z prohlížeče nebo provoz jen s relativním časem |
| Firmware | `/firmware` | OTA souborem `.pio/build/<environment>/firmware.bin` |

Interval lze nastavit na 60–3600 s, jas 1–255 a timeout 5–120 s. Historie nabízí posledních 64 uložených relací; úplné CSV zahrnuje i starší dochované relace.

Konfigurace se validuje a zapisuje jako jediný NVS blob. V záložce Wi-Fi se zkoušejí neprázdné pozice 1–5 postupně, každá nejvýše 15 s. Prázdné SSID pozici vypne. Prázdné heslo ponechá známé heslo podle SSID i při přesunu do jiné pozice; nová chráněná síť vyžaduje heslo. Otevřená síť se označuje výslovně. Skryté SSID lze zadat ručně; připojení nevyžaduje jeho nalezení skenem. Scan běží na USB asynchronně a nabízí nejvýše 20 různých pojmenovaných sítí; výběr předvyplní SSID, chráněnost a případné uložené označení skryté sítě. Krátký výpadek HTTP při skenu web zkusí překlenout opakováním.

Import/export nezahrnuje hesla. Import nejprve zobrazí náhled. Hesla známých SSID se zachovají; nové chráněné sítě je třeba nejprve uložit s heslem v záložce Wi-Fi. Změna sítí se plně projeví po restartu; webové heslo platí ihned. Dlouhé vlastní heslo displej nevypisuje celé. Staré nastavení jedné sítě se načte do první pozice. Konfigurační formát v2 a OTA značka `CONFIG=2` brání běžnému OTA návratu k firmwaru, který pět sítí neumí; první přechod z 0.4.x vyžaduje USB nahrání.

HTTP Basic autentizace je ve výchozím stavu zapnutá a lze ji vypnout v Nastavení → Přístup k webu. Přepínač platí i pro CSV a OTA; heslo webu a chráněného AP se zachová, AP tím nevznikne otevřené. Náhodný CSRF token se pro změny vyžaduje i bez přihlášení. POST vyžadují servisní napájení. HTTP nemá TLS; rozhraní je určeno do důvěryhodné místní sítě, nikoli k vystavení na internet.

HTTP příjem má omezené délky a čas: JSON do 4096 B (buffer na haldě podle skutečné velikosti), běžný požadavek nejvýše 3 s, OTA nejvýše 180 s a 10 s bez příchozích dat. OTA přijímá jeden soubor `firmware` a streamuje ho po blocích. Zápisy do klienta mají také časový limit; klient, který přestane číst, se odpojí a neúplný CSV/JSON přenos se nevydává za dokončený.

## Historie, čas a baterie

Záznam má 24 B, formát v2 a CRC16-CCITT; čtení zůstává kompatibilní s v1. Obsahuje relaci, uplynulé sekundy, volitelné UTC, teplotu po 0,01 °C, vlhkost po 0,01 % RH, tlak v Pa a příznaky typu čidla a dostupnosti vlhkosti. Bez vlhkosti je uloženo 0xFFFF a její příznak není nastavený. U v1 platné měření znamená BME280 s vlhkostí, včetně skutečných 0 %. Rozlišení záznamu není přesností senzoru.

Minutový interval: 34 560 B/den, přibližně 1,04 MB/30 dní plus režie. Nejstarší bloky se odstraňují podle uplynulého času ve stejné relaci nebo při zaplnění 90 % kapacity. Retence je přibližná, po blocích až 1440 záznamů; může být o blok delší nebo zkrácená režií. U předchozích relací rozhoduje kapacita, protože skutečné stáří přes výpadek napájení neznáme. UTC se pro mazání nepoužívá; chybně nastavené datum tak historii nezestárne.

**Správné datum není podmínkou správného měření, intervalů ani historie.** Plán a grafy používají monotónně uplynulé sekundy v jedné relaci. RTC čas pokračuje přes deep sleep, včetně předčasného probuzení tlačítkem. Změna UTC plán neposune.

UTC je volitelný popisek získaný NTP nebo z prohlížeče. NTP lze vypnout a tlačítkem „Používat jen relativní čas“ také odstranit aktuální UTC. Záznamy bez UTC se zpětně nepřepisují; CSV ponechá datum prázdné. Dříve uložené datum se změnou nastavení nemění.

Po resetu nebo zapnutí na baterii proběhne jeden pokus o NTP při zapnuté automatické synchronizaci: nejvýše 15 s na každou z pěti sítí a dalších 8 s na odpověď NTP, celkem nejvýše 83 s. První vzorek se uloží až po tomto pokusu; další měření pokračují v pravidelném intervalu. Pokus vyžaduje známé napětí alespoň 3,50 V, vynechá se po brownoutu a při nepotvrzeném OTA startu. Při poklesu pod 3,40 V nebo připojení USB se ukončí. Po dokončení se rádio vypne; na baterii nevzniká AP ani web. Při časovaném ani tlačítkovém probuzení z deep sleep se pokus neopakuje. Nedostupná Wi-Fi/NTP neblokuje následné měření. Na USB se sítě zkoušejí také v pořadí; při neúspěchu zůstane záložní AP a další cyklus připojování začne po 60 s.

Po resetu/odpojení baterie vznikne nová relace. Délku vypnutí bez externích hodin nelze zjistit, proto se různé relace nespojují do zdánlivě souvislého grafu ani podle UTC. Starší relaci lze vybrat i bez data; její graf končí posledním uloženým vzorkem. CSV za rozsah filtruje podle relativního času vybrané relace, úplné CSV zachová všechny. Výpadky a chyby senzoru vytvářejí mezery.

Úložiště opravuje neúplný konec zápisu, přeskakuje chybné CRC a odmítne zapisovat za kompletní záznam neznámé verze. Po chybě zápisu zastaví logování do dalšího startu. Chybějící senzor neblokuje web a uloží se jako neplatné měření.

### Diagnostika senzoru

Od 0.2.1 ukazuje displej konkrétní chybu senzoru; `/api/status` obsahuje `sensor_error`, `sensor_address` a `sensor_chip_id`. Sériová linka 115200 vypisuje ACK, chyby Wire a identifikátor čipu (BME280 očekává 0x60). Timeout komunikace znovu vynutí inicializaci čidla.

Před inicializací se krátce ověří, zda lze obě linky nezávisle ovládat přes open-drain. Pokud některou linku nelze stáhnout nebo zůstává nízká, firmware uvolní piny, zobrazí chybu a zastaví další I2C pokusy do resetu nebo výslovné diagnostiky. Po opravě zapojení resetuj desku.

Po odeslání znaku `i` přes sériovou linku provede diagnostiku: kontrolu linek, softwarové čtení ID a hardwarový scan na 100/10 kHz, případně s prohozením SDA/SCL. Při elektrické chybě se test ihned zastaví; při opakovaných chybách řadiče se scan zkrátí. Na konci se obnoví standardní piny 21/22. Tato operace je určena pro samostatné připojené BME280 a nezapisuje do historie ani konfigurace; běžné měření poté pokračuje.

Znak `v` vypíše poslední uložený záznam jako CSV včetně dostupnosti vlhkosti a typu čidla. Diagnostiku lze používat i s BMP085/BMP180.

ADC34 měří společnou napájecí větev. Na USB se proto napětí baterie nezobrazuje; procenta nabití se neodhadují. Pod 3,40 V (konzervativní práh, nutná kalibrace) se měření pozastaví a napájení kontroluje po 15 minutách. Toto omezení spotřeby nenahrazuje hardwarovou ochranu akumulátoru.

## OTA a návrat

OTA zapisuje neaktivní oddíl. Kontroluje obraz ESP32, velikost a značku kompatibility projektu/varianty/formátu dat/tabulky oddílů. Značka chrání před chybným výběrem souboru; **není kryptografickým podpisem**. Při přenosu se neusíná a měření se pozastaví. Přerušený přenos se zahodí. Při odpojení USB během uploadu pokračuje pouze s dostatečnou baterií (měřených alespoň 3,65 V).

Předkompilovaný Arduino bootloader nemá zapnutý automatický rollback ESP-IDF. Použit je **aplikační boot guard v NVS**: uloží předchozí a cílový oddíl; první start nové aplikace zapne watchdog a musí potvrdit konfiguraci, připojené úložiště a dostupné AP/LAN při servisu. Chybějící BME280 rollback nezpůsobí. Po resetu nepotvrzeného startu guard vybere předchozí aplikaci.

Ochrana pokrývá selhání po spuštění guardu. Neřeší selhání před vstupem do aplikace, pozdější logické chyby po potvrzení ani změny bootloaderu/oddílů. Budoucí změny persistentních formátů musí umožnit návrat k předchozí verzi.

## Testy

```sh
pio run -e ttgo-t-display -e ttgo-t-display-usb-sense -e ttgo-t-display-service -e lilygo-t-display-s3
python tools/check.py
```

Host kontroly potřebují C++11 `g++` a Node.js; mimo PATH použij `--cxx <cesta>` a `--node <cesta>`. Spouštějí skutečný kód formátu, hodin, plánování, úložiště, konfigurace a síťového automatu nad souborovým testovacím prostředím a skutečný JS webu nad simulovaným API. Nepotvrzují chování flash, ADC, Wi-Fi ani spánku na ESP32.

GitHub Actions sestaví všechny varianty, provede kontroly a uloží firmware, bootloader a tabulku oddílů jako artefakty. Viz [plán ověření na desce](docs/VALIDATION.md) a [přehled implementace](docs/IMPLEMENTATION.md).

Dlouhodobá kontrola připojeného servisního zařízení (pouze čtení):

```sh
python tools/soak.py --url http://192.168.0.120 --port COM14 --seconds 21600 --output work/soak-run
```

Sériový port je volitelný; jeho otevření desku neresetuje. Se zapnutým přihlášením předej heslo proměnnou prostředí `TDLOGGER_ADMIN_PASSWORD` (uživatel `admin`). Výstupy neobsahují heslo ani CSRF token. Každý běh potřebuje novou výstupní složku. Kontrolují se stav, graf, CSV, časování zápisů, restarty a paměť. Soubor `stop` ve výstupní složce běh ukončí. Na Windows proces dočasně brání automatickému uspání počítače, bez změny uloženého napájecího plánu. Tento USB test neověřuje bateriovou výdrž.
