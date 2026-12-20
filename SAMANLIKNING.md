# Samanlikning: PXPlay, vår versjon og vanleg chiaki-ng (2026-12-06)

**Det viktigaste først:** Alle tre får same straum frå PS5-en: 1080p, om lag 20–25 Mbit/s i snitt i spel. Taket på 1080p kjem frå PS5-en, også Pro-en. Skilnaden ligg i kva klienten gjer med straumen.

## Forseinking

| | Vanleg chiaki-ng | PXPlay | Vår versjon |
|---|---|---|---|
| Ein tapt pakke | Stoppar biletet 12–14 ms | Ikkje målt | Ingen stopp, FEC reparerer |
| Lyd bak biletet | 30–40 ms | Ikkje målt | Om lag 35 ms (med ny gap-beskyttelse mot hakk) |
| Kontrollen lesast kvart | 4 ms | Ikkje målt | 2 ms |
| Jamning av bilete | Ingen, så det hakkar meir | «Balanced» | 2,5–4 ms, tilpassar seg nettet |
| Skjerm | 144 Hz, så 30/60 fps rykkjer | 144 Hz | Byter til 120 Hz under spel |
| Dekoding | D3D11 | Vulkan | Vulkan, 0,25 ms |
| Tid før spelet startar | Om lag 37 s | Ikkje målt | Om lag 26 s |

## Kvalitet

| | Vanleg chiaki-ng | PXPlay | Vår versjon |
|---|---|---|---|
| Oppskalering til 1440p | Standard | «High quality»: 6,7 ms og gav dårlegare score i testen vår | Spline16 + mild skarpheit + fjerning av striper: om lag 3 ms |
| Mørke parti | sRGB | Ikkje sjekka | sRGB som standard (Full + RGB i Intel-drivaren; BT.1886 valfritt via `CHIAKI_EXP_SDR_PASSTHROUGH=1`) |
| Kvalitetsfall kvart 10. min | Ja: PS5-en fekk melding om om lag 74 % tap | Ikkje kjent | Retta |
| FSR4 / AI | Nei | Berre på AMD, ikkje på Intel | Testa og fjerna: ingen synleg gevinst, men meir forseinking |
| Vibrasjon | Grunnleggjande | Ekte DualSense over Bluetooth | Ekte DualSense over Bluetooth |

## Kort sagt
- **Vanleg chiaki-ng** har fleire kjende feil som gjev hakk, ekstra forseinking og periodiske kvalitetsfall.
- **PXPlay** har eit tyngre skaleringsoppsett som ikkje gjev betre bilete på denne maskina. Den største fordelen var vibrasjonen, og den har vi no òg.
- **Vår versjon** er rimeleg sikkert den raskaste og jamnaste av dei tre på denne PC-en. Det er likevel ikkje bevist mot PXPlay, for den totale forseinkinga til PXPlay har vi aldri målt. Biletskarpheita er om lag lik i alle tre, fordi PS5-en avgrensar ho.

*Kjelder: loggar og målingar 2026-12-04 til 2026-12-06 (sist ei 15-minutts GTA-økt 13:52–14:07: 0 tap, pacar 2,5–4 ms, QP om lag 14).*
