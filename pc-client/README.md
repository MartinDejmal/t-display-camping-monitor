# T-Display · Analýza výletu

Z kořene repozitáře spusť lokální server:

```sh
python pc-client/serve.py
```

Otevři [127.0.0.1:8765](http://127.0.0.1:8765/) v desktopovém Chrome nebo Edge. Server poslouchá pouze na loopbacku. Soubory a USB data zpracovává prohlížeč místně. Stažený HTML report funguje i po vypnutí serveru.

1. Připoj T-Display nebo T-Display S3 přes USB s firmwarem **0.7.0** nebo novějším. Zavři sériový monitor a vyber port v nabídce **Stáhnout z loggeru přes USB**. Stažení můžeš zopakovat s druhou deskou. Klient drží historie obou desek odděleně podle jejich ID. Starší historii přidáš přes CSV export z webu loggeru.
2. Přidej jeden nebo více souborů GPX/TCX z Garminu najednou. Pro časovou korelaci použij export zaznamenané aktivity s polohou a časem jednotlivých bodů. Trasa bez časů se vykreslí jako linie.
3. Vyber historii a relaci. Párování používá UTC. Posun přičítá sekundy k času loggeru. Pro řádky s chybějícím UTC lze zadat absolutní začátek relace ve formátu ISO 8601 s časovým pásmem. Časy mezi úseky, při delší GPS mezeře nebo při překrývajících se GPS úsecích zůstanou bez polohy.
4. Ulož HTML report nebo rozšířené CSV. Mapa je vlastní nákres stopy bez podkladových dlaždic. Report ukazuje dostupné veličiny a výšku, rozsahy a pokrytí GPS. Odhad doby pod nulou vychází z lineární interpolace mezi sousedními platnými vzorky. Tisk prohlížeče umožní uložit report do PDF.

## USB protokol

Na portu 115200 odešle klient znak `x`. Firmware pošle `TDH/1 BEGIN <board> <id>`, hlavičku a řádky stejného CSV jako ve webovém exportu. Po každých osmi řádcích očekává potvrzení `+`. Výsledek `TDH/1 END <count> <crc16>` potvrzuje počet a CRC-16/CCITT-FALSE nad řádky včetně CRLF, bez hlavičky. USB odpojení, chyba čtení nebo timeout ukončí přenos. Přenos čte snímek historie a během něj může u dlouhých exportů zpozdit další plánovaný vzorek.

Typické cíle pro aktualizaci jsou `lilygo-t-display-s3` a `ttgo-t-display-usb-sense`. Vždy použij variantu odpovídající zapojení desky. USB export nepotřebuje Wi-Fi.
