# Testliste for neste speleøkt (oppdatert 2026-12-20)

Spel minst **20-30 minutt**, gjerne GTA eller eit anna 30 fps-spel. Lukk appen etterpå, så les vi loggen.

## 1. Biletet (viktigast)
- [ ] Skjermen står på **Full + RGB** (i Intel Graphics). Ser svart ut som svart, og ikkje gråaktig?
- [ ] SDR passthrough er no **av** som standard (ingen ekstra lysning i mørke parti). Ser natthimmel og skuggar normale ut?
- [ ] Ser du framleis striper i mørk himmel? («Picture filters» skal vere **på** i F1.)
- [ ] AI-detalj er fjerna. Skarpheit i F1 fungerer som før.

## 1a. Tailscale / direkte-IP-test (ny)
- [ ] Prøv tilkopling via Tailscale `/32`-rute (manuell konsoll med PS5-ens LAN-IP, utan PSN). Kor raskt koplar han til (venta 1-3 s mot ~26 s over PSN)?
- [ ] Sjekk med `tailscale ping` at sambandet er **direct (UDP)** og ikkje DERP-relay.
- [ ] Sjekk i sesjonsloggen: `[netquality] launch ... mtu=` (venta ~1280 utan fragmentering) og om 1-minutt-hoppa i RTT og 20 s-lydpausane forsvinn samanlikna med PSN.
- [ ] Viss du bruker automatisk Heime/Borte over Tailscale `/32`: kjem varsel/hint om Borte-profil etter ~35 s når RTT er >= 10 ms?

## 1a2. PSN først (ny)
- [ ] Heime, med Tailscale på: går Play framleis rett over heimenettet (F1 viser ikkje PSN)?
- [ ] Borte, med Tailscale på: går Play over PSN, og viser kortet «Over internet»?
- [ ] Borte: Settings → Advanced → «Use Tailscale when away» på. Går Play over Tailscale då?
- [ ] Når PSN feilar og Tailscale er på: kjem knappen «Play over Tailscale» på feilskjermen?
- [ ] Under spel over PSN: slå av nettet på PC-en i eit minutt og på att. Kjem straumen tilbake av seg sjølv, og kor mange forsøk tok det?
- [ ] Gjer det same, men trykk «Cancel». Kjem du rett heim, og kan du trykke Play att?
- [ ] Over PSN: byt bitrate i F1 og trykk «Reconnect to apply». Kjem straumen tilbake?

## 1b. Tilkopling (ny i dag, frå andre forkar)
- [ ] Går fjerntilkoplinga merkbart raskare? (ca. 10–12 s kortare: ingen 10 s venting, UPnP parallelt)
- [ ] Hender det at tilkoplinga feilar oftare enn før?
- [ ] Avbryt ei tilkopling midt i: frys appen?

## 1c. Biletfilter av og på (ny)
- [ ] Trykk **Ctrl+R** under spel (eller F1 → «Picture filters»). Av: biletet blir berre forstørra, utan skarpheit eller stripe-fjerning. Valet blir hugsa til neste gong.
- [ ] Trykk Ctrl+R att for å samanlikne. Kva ser best ut?

## 1d. Ryddigare menyar (ny)
- [ ] F1 under spel: er menyen ryddig nok? Det mindre viktige ligg under «More».
- [ ] Settings → Stream: er det nok å velje berre profilen? Biletfrekvens, bitrate, kodek og oppløysing ligg no under «Show advanced settings».
- [ ] Settings → About: «Export settings» har to knappar. Den med innlogging skal åtvare før ho lagrar.
- [ ] Heimeskjermen har ikkje lenger knapp for å slå av søket. Finn appen PS5-en av seg sjølv?
- [ ] Tastatur og mus er no av. Fungerer F1, F2 og F11 framleis?
- [ ] Rør flata på handkontrollen utan å klikke: skjer det ingenting i spelet? Fungerer eit ekte klikk (til dømes kartet)?

## 1e. Nye filter (19:26)
- [ ] Ser biletet normalt ut (ingen rare fargekantar rundt tekst eller HUD)?
- [ ] Kjennest det like raskt som før? (ca. +0,6 ms GPU)
- [ ] F2 under spel: rada «Picture» viser det som faktisk køyrer (til dømes «lanczos AR + colour edges + deband + ZeroWave-43 50 %»).
- [ ] Skarpheit 0 % i F1 skal no vere heilt av (står «0 %»).

## 2. Forseinking og jamnheit
- [ ] Kjennest kontrollen like rask eller raskare? (pacaren ventar no kortare på roleg nett)
- [ ] Meir hakking enn før? (Borte-bitrate er no 120 Mbit/s)

## 3. Lyd og kontroll
- [ ] Knepp eller hakk i lyden? (ny fiks 16:43: skal vere mykje sjeldnare, lyden kan vere ørlite seinare)
- [ ] Kjennest lyden merkbart etter biletet? (venta +15 ms, bør ikkje merkast)
- [ ] La PC-en stå over 15 min med berre handkontrollen: held han seg vaken, og skjermen på?
- [ ] Kjennest kontrollen og vibrasjonen like bra som før?
- [ ] «Vibration strength» i F1 → Controls: 100 % skal kjennast som før. Er kontrollen heilt still på 0 %, og sterkare på 200 %? Prøv både med kabel og Bluetooth.
- [ ] Opnar L1+R1+L3+R3 framleis menyen, om du brukte han før?

## Skriv berre kort til Claude etterpå
Til dømes: «svart betre, skuggar ok, ingen striper, ingen hakk».

---
*Om noko blir verre: vi kan setje Borte-bitraten tilbake til 100, slå av `CHIAKI_EXP_AUDIO_LOWLAT=0`, eller rulle tilbake til førre `chiaki.exe.bak-*` i installasjonsmappa.*
