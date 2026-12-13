# ESP32 Vocal FX - specyfikacja

Wersja robocza 0.4, 2026-12-13. Punkty oznaczone **(propozycja)** nie są jeszcze zatwierdzone przez Jakuba. Liczby to punkt startu do strojenia uchem.

## 1. Cel

Stołowe pudełko z efektami do wokalu i melodyki, na próby i do grania na żywo: delay, filtr i reverb, boost oraz w pełni analogowy tor dry. Jeden mikrofon (Shure SM58) do wokalu i melodyki. Pedał ekspresji to must-have.

## 2. Zasada panelu

Panel jest narzędziem kreatywnym, jak w Sirenotronie: można eksperymentować bez zastanawiania się, co dana gałka zepsuje.

- **Gałki na wyższym poziomie abstrakcji** (jak SPACE) zamiast surowych parametrów, bo to pomaga na scenie.
- **Każde ustawienie gałek i przełączników jest bezpieczne i muzyczne:** bez niekontrolowanego sprzężenia wewnątrz pudełka i bez trzasków w głośnikach.
- W CHAOS delay może się wzbudzać, ale z sufitem na głośność, a skręcenie FEEDBACK go gasi.
- Parametry ustawiane raz trafiają do urządzenia (konfiguracja firmware lub trymery), nie na panel.
- Bez pedału pudełko potrafi tyle samo co z pedałem.
- Sprzężenia akustycznego (mikrofon i głośniki) pudełko nie wykluczy, ale ma go nie prowokować.

## 3. Baza sprzętowa

- RudeBox: ESP32 Audio Kit V2.2 (ESP32-A1S, ES8388), 8-kanałowy przetwornik ADS7830 po I2C, potencjometry na panelu, dioda. Kod bazowy: https://github.com/jakubthedeveloper/RudeBox
- Zasilanie: wejście 9 V DC, w środku przetwornica na 5 V DC, dostępne oba napięcia (z pamięci, do sprawdzenia w etapie 0).
- Układ wejściowy pada wylatuje. Wbudowany mikrofon musi pozostać usunięty (dzieli wejście kodeka z LINE IN).
- Zewnętrzne pasywne DI na wejściu (odwrócony) i na wyjściu. Przeniesienie ich do obudowy jest na razie poza zakresem.

## 4. Tor sygnału

```
Analog:   SM58 -> reversed DI -> GAIN/BOOST -+-> DRY switch ----------> SUM -> VOLUME -> DI -> mixer
                                             |                           ^
                                             +-> codec ADC   codec DAC --+

Digital (wet only):

voice -> SEND -> DELAY -> FILTER -+--------------------> (+) -> soft clip -> DAC
                                  |                       ^
                                  +-> (+) -> REVERB ------+
                                       ^
voice -> FILTER -----------------------+

send = PEDAL_MIN + pedal * (SEND - PEDAL_MIN)        (pedal = 1.0 when unplugged)
```

- Pedał zmienia tylko wejście delaya. Reverb zawsze dostaje głos.
- Filtr stoi między delayem a reverbem, poza pętlą feedbacku. Działa na słyszane powtórzenia i na to, co wchodzi do reverbu.
- Blok reverbu ma własne dry i wet: dry to przefiltrowane powtórzenia delaya, wet to sam reverb.
- Głos wchodzi do reverbu przez filtr o tych samych ustawieniach **(propozycja)**. Nie trafia do dry reverbu, bo jest już w torze analogowym (cyfrowa kopia dawałaby efekt grzebieniowy).

## 5. Część analogowa (nowa płytka)

- Stopień wzmocnienia na wejściu o dużej impedancji wejściowej, 470 k lub więcej (propozycja). Bazowy gain ustawiany raz trymerem w środku.
- Przełącznik BOOST. Siła boostu ustawiana raz trymerem w środku, zakres około 0 do +12 dB. Boost jest przed rozdziałem, więc działa na dry i na efekty.
- Przełącznik DRY wycisza tylko dry na sumatorze. Efekty nadal dostają głos.
- Sumator dry i wet. Dry nigdy nie przechodzi przez kodek.
- Główna głośność (VOLUME) stoi za sumatorem i reguluje dry i wet razem. Obecny potencjometr VOL zostaje w swoim miejscu na panelu.
- Za VOLUME bufor, żeby DI nie obciążało potencjometru **(propozycja)**.
- Przełączanie i włączanie zasilania bez stuków.
- **Zabezpieczenie wejścia kodeka jest obowiązkowe.** Stopień zasilany z 9 V może przesterować wejście kodeka pracującego na 3,3 V. Stare diody Schottky do masy zniekształciłyby sygnał liniowy, więc nie można ich użyć w obecnej formie.
- Zasilanie z 9 V z własną filtracją i napięciem odniesienia w połowie zasilania. Z dala od przetwornicy i ESP32.

## 6. Część cyfrowa

Ogólnie: mono, 44,1 kHz, na wyjściu tylko wet, analogowy bypass w kodeku wyłączony, wzmacniacz mocy na płytce wyłączony, WiFi i Bluetooth wyłączone.

### Delay

- TIME tylko gałką, bez tap tempo.
- TIME działa jak w taśmie: podczas zmiany czasu powtórzenia zmieniają wysokość, a zmiana płynie z bezwładnością. Bez gwałtownych skoków. Czas dochodzenia to stała do strojenia i element do dopracowania.
- Zakres czasu około 50 ms do 1,5 s (propozycja).
- FEEDBACK w dwóch trybach:
  - SONG: maksimum 0.95 na start.
  - CHAOS: zachowuje się jak obecny delay (samooscylacja dozwolona). Szczegóły do omówienia.
- Poziom powtórzeń ustalony w konfiguracji. Gra się sendem.
- Jedno brzmienie powtórzeń, które działa dobrze, zamiast kilku opcji TYPE. Do omówienia.

### Filtr

- FILTER ustawia częstotliwość.
- FOCUS: na minimum filtr jest neutralny, dalej pasmo się zwęża i jest lekko podbijane. To nie ma być rezonans. Na start maksimum około +4 dB.
- Wygładzanie podczas kręcenia.

### Reverb

- Jeden algorytm plate, długi DECAY nadający się do padów.
- SPACE: jedna gałka, która podnosi poziom i długość reverbu. Powtórzenia delaya zostają bez zmian.

### Zabezpieczenia

- Miękki klipper w pętli delaya i na wyjściu wet. Nie chroni toru dry.
- Podbicie jest tylko w filtrze, poza pętlą feedbacku. Filtry wewnątrz pętli tylko tną.
- Send delaya ma lekko obcięty dół.

## 7. Sterowanie

| Element | Typ | Czyta ESP32 | Funkcja |
|---|---|---|---|
| SEND | gałka | tak | ile głosu wchodzi do delaya, pedał działa od PEDAL_MIN do tej wartości |
| TIME | gałka | tak | czas delaya |
| FEEDBACK | gałka | tak | feedback delaya |
| SPACE | gałka | tak | poziom i długość reverbu |
| FILTER | gałka | tak | częstotliwość filtra |
| FOCUS | gałka | tak | zwężenie i lekkie podbicie |
| VOLUME | gałka | nie (analog) | głośność wyjścia, dry i wet razem |
| DRY | przełącznik | nie (analog) | dry wł./wył. |
| BOOST | przełącznik | nie (analog) | boost wł./wył. |
| SONG/CHAOS | przełącznik | tak | tryb delaya |

- Parametr PEDAL_MIN w konfiguracji firmware, domyślnie 0.
- Gniazdo pedału ze stykiem przełączającym: bez wtyczki na wejściu jest pełne napięcie, więc firmware nie musi wykrywać pedału **(propozycja)**.
- Istniejąca dioda pokazuje, że wejście kodeka jest blisko przesterowania **(propozycja)**.
- Czerwony przycisk zostaje na razie bez funkcji.

## 8. Elektronika sterowania

- Wystarczy obecny ADS7830: 6 gałek (SEND, TIME, FEEDBACK, FILTER, FOCUS, SPACE), pedał i SONG/CHAOS to 8 kanałów. VOLUME nie idzie na ADS7830.
- Górny rząd panelu: SEND, TIME, FEEDBACK, FILTER, FOCUS, VOLUME.
- Dolny rząd: dioda, SPACE (na gotowym potencjometrze), SONG/CHAOS (w dziś pustym miejscu), DRY, BOOST, czerwony przycisk.
- ADS7830 ma 8 bitów: wygładzanie i histereza nie mogą dawać słyszalnych schodków ani falowania, zwłaszcza na TIME.

## 9. Firmware

- **(propozycja)** Nowy projekt firmware na sterownikach z RudeBoxa (ES8388, ADS7830, I2S). Repozytorium RudeBox zostaje drum synthem.
- Bufor delaya w PSRAM, bufory reverbu w wewnętrznym RAM.

## 10. Etapy

| Etap | Zakres | Gotowe, gdy |
|---|---|---|
| 0 | Otworzyć pudełko: zmierzyć 9 V i 5 V, usunąć układ pada | Fakty wpisane do tej specyfikacji |
| 1 | Płytka analogowa na płytce stykowej: gain, boost, przełącznik DRY, sumator, VOLUME, zabezpieczenie | SM58 brzmi czysto i dość głośno przy głośności z próby, bez brumu i pisków przy włączonym ESP32 |
| 2 | Przelot przez kodek w torze wet oraz test obciążenia procesora wstępnym delayem, filtrem i plate | Szum i poziom zaakceptowane, zapas procesora potwierdzony |
| 3 | Delay: send, pedał, TIME jak w taśmie, limit SONG, klipper | TIME działa płynnie, pedał działa z wtyczką i bez |
| 4 | Filtr i reverb | Długie pady z ruchem filtra, bez niekontrolowanego dzwonienia |
| 5 | Panel i obudowa, strojenie na próbie | Każde skrajne ustawienie bezpieczne przy włączonym mikrofonie; ustalone: feedback SONG, boost, FOCUS, czas dochodzenia TIME |

## 11. Główne ryzyka

1. Szum od przetwornicy i ESP32 obok stopnia mikrofonowego.
2. Moc procesora ESP32 na delay, filtr i plate jednocześnie.

## 12. Otwarte pytania

- CHAOS: przełącznik czy gałka "normalnie -> kosmicznie"? Co robi pod spodem. Gałka może zająć miejsce i kanał przełącznika SONG/CHAOS.
- Brzmienie powtórzeń delaya.
- Modulacja filtra, do rozważenia.
- Model i okablowanie pedału ekspresji (ten od EHX Blurst).

## Nice-to-have

- WOBBLE: modulacja jak MOD w obecnym delayu z depth i speed na max.

## Poza zakresem

Tap tempo i licznik BPM, analogowy limiter, elektronika DI w obudowie, kilka typów delaya.
