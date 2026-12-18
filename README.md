# BRUER BLEEPY — a bleep machine for the M-VAVE FM-1

Custom firmware that turns the M-VAVE FM-1 pocket synth into a **bleep / hypnotic-techno machine**: a 16-step random
sequencer, a voice built on **seven sound engines adapted from Mutable Instruments Plaits** (analog, waveshaper, modal,
string, kick, wavetable, hi-hat) with a resonant low-pass filter, a tempo-synced delay, a reverb, an assignable LFO, and
**motion recording**: knob movements you make while it plays are recorded and looped with the pattern. Made for live use
next to a drum machine. Unofficial, independent of M-VAVE.

> **Use at your own risk.** Installing custom firmware is done at your own responsibility. The installer only writes the
> app area; the bootloader (with its USB-MIDI recovery mode) is untouched, and the stock firmware can be restored from the
> "Back to the stock firmware" page of the fm1-base installer. No warranty (see LICENSE).

## Download

Get `bleep-fm1.fwsc` from the [Releases](../../releases) page and install it with fm1-base's installer
(`tools/fm1_install.py`, over USB-MIDI, FM-1 connected), or with the web installer of fm1-base.

**0.4 changes the slot format: slots saved with 0.3 will not load.**

## Before you flash

Advice from the r/MVaveFM1 community (see their guide, [Before you flash / if your FM-1 won't boot](https://www.reddit.com/r/MVaveFM1/comments/1xzt2xq/read_this_before_flashing_custom_firmware_or_if/)):
make a full backup first, use only FM-1-compatible firmware with its matching installer, and do not interrupt the update
(keep the installer tab in the foreground, do not unplug the FM-1, do not let the computer sleep). If it will not boot:
hold **PLAY** while powering on for the bootloader recovery menu, or **REC** for Download Mode. If unsure, stop and ask
with your firmware version, installer, OS, cable and the full error message.

## Quick tour

- **PRESET encoder** picks the engine: ANALOG, WAVESHAPER, MODAL, STRING, KICK, WAVETABLE, HI-HAT. Each has three knobs, HARMONICS / TIMBRE / MORPH, as on Plaits.
- **White keys** (16): step triggers. Tap = toggle. Hold a white key and turn **K1-K4** to edit that step: decay, cutoff, velocity, note.
- **Black keys** (11): which parameter groups the random draw touches (triggers, notes, scale, harmonics, timbre/morph, decays, pitch env,
  resonance, filter env, LFO); the last one switches the LFO between free-running and locked to the clock.
- **SEQ** new random sequence · **ARP** small mutation · **SAVE** / **HOME+SAVE** save / recall slot.
- **REC**: press PLAY, then REC, and turn K1-K4 or the ALGORITHM encoder (cutoff). The movement is written step by step and played back in a loop, gliding between steps. Press REC again to stop. Six lanes (one per parameter); **HOME+REC** clears them all; they are saved with the slot.
- **ALGORITHM encoder** = filter cutoff, on every page. **EDIT** again: VOICE page (timbre env, morph env, SUB, DRIVE). **FX** again: DELAY, then REVERB.
- Notes always fill all 16 steps; when a note is still ringing over an untriggered step, the pitch jumps to that step's note (legato, no new attack).
- Clock: internal, or external MIDI clock (24 ppq, Start/Stop/Continue) over USB or the 3.5 mm TRS MIDI input.

CPU on the device: about 32% in the worst case (Modal engine with LFO, delay and reverb on).

Full control reference (in Italian) below.

## Build

```
git clone https://github.com/bruer80/fm1-bleep && cd fm1-bleep
git clone --recurse-submodules https://github.com/charlesvestal/fm1-base base
sh base/tools/setup_toolchain.sh        # see fm1-base's README (JieLi toolchain, runs in a container on macOS)
python3 base/tools/build.py .           # -> build/bleep-fm1.fwsc
python3 base/tools/fm1_install.py build/bleep-fm1.fwsc
```

Host simulator (no hardware): `python3 base/tools/build.py . --host`, then `build/host/bleep-fm1_host tests/sim.txt`.
Engine tests: `cc -O2 -ffp-contract=off -std=c99 -Ibase/include -Idsp dsp/bleep.c dsp/fx.c dsp/plaits.c tests/test_engine.c -lm -o test_engine && ./test_engine`.

Note: the package identity `id_prefix = "FM-1_7501"` in `fm1.toml` is a development value. Saved slots use the same flash
offsets as other fm1-base firmwares, so installing one over another can erase the other's slots. Status: tested in the
simulator and on one FM-1; external clock sync verified with a drum machine through a Type A TRS adapter.

## License and credits

MPL-2.0 (see `LICENSE`). Built on [fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and
[felucca-bsp](https://github.com/hugelton/felucca-bsp) by Leo Kuroshita, both MPL-2.0 (full credits in fm1-base's CREDITS.md).

The sound engines are adapted from [Plaits](https://github.com/pichenettes/eurorack/tree/master/plaits) and stmlib by
Mutable Instruments (Émilie Gillet), MIT licence: the notice is in `LICENSE-PLAITS.txt`. The wavetable data is generated
from Plaits's own tables (`tools/gen_plaits_waves.py`). This project is not affiliated with Mutable Instruments.

---

# Italiano

Una bleep machine per la M-VAVE FM-1, pensata per suonare dal vivo insieme a una drum machine. Non ufficiale, indipendente da M-VAVE.

### Prima di installare

Consigli dalla community di r/MVaveFM1 (guida: [Before you flash / if your FM-1 won't boot](https://www.reddit.com/r/MVaveFM1/comments/1xzt2xq/read_this_before_flashing_custom_firmware_or_if/)):
fai prima un backup completo, usa solo firmware per FM-1 con il suo installer e non interrompere l'aggiornamento (installer in primo piano,
FM-1 collegata, computer che non va in stop). Se non parte: tieni premuto **PLAY** all'accensione per il menu di recupero del bootloader,
oppure **REC** per la modalità Download. Se hai dubbi, fermati e chiedi indicando versione del firmware, installer, sistema, cavo e messaggio di errore completo.

## Cosa fa

1. **Sequenze casuali**: un pulsante genera una nuova sequenza, da 1 a 16 step. I trigger possono essere casuali oppure assegnati a mano (tasti bianchi).
2. **Voce con sette motori di Plaits** (analogico, waveshaper, modale, corda, cassa, wavetable, hi-hat), con filtro passa-basso in uscita. L'encoder PRESET sceglie il motore.
3. **LFO assegnabile**: 5 forme d'onda, 9 destinazioni.

### La voce

I motori sono riscritti in C a partire da [Plaits](https://github.com/pichenettes/eurorack/tree/master/plaits) di Mutable Instruments (Émilie Gillet, licenza MIT, testo in `LICENSE-PLAITS.txt`). Ogni motore ha tre manopole, le stesse di Plaits: **HARMONICS**, **TIMBRE**, **MORPH**.

| Motore | HARMONICS | TIMBRE | MORPH |
| --- | --- | --- | --- |
| ANALOG | intervallo tra le due voci (unisono, quinta, ottava…) | onda quadra e sync | forma dell'onda a dente di sega |
| WAVESHAPER | forma del waveshaper | apertura del wavefolder | pendenza dell'onda |
| MODAL | struttura: la spaziatura dei parziali | luminosità | smorzamento |
| STRING | struttura: tra corda morbida e rigida | luminosità | smorzamento |
| KICK | quantità di FM e saturazione | tono | decadimento |
| WAVETABLE | la banca di onde (4 banche da 64 onde: additive, formanti, vocali/digitali) | posizione nella tabella, asse 1 | posizione nella tabella, asse 2 |
| HI-HAT | quanto rumore | tono | decadimento |

Il kick suona due ottave sotto la nota della sequenza, così le stesse note danno una cassa senza cambiare ottava.

MOD DECAY chiude, dopo ogni nota, TIMBRE e MORPH (di quanto lo decidono TIMBRE ENV e MORPH ENV, nella pagina VOICE) e il filtro; AMP DECAY è il volume; PITCH ENV e PITCH DEC danno la caduta di pitch. SUB aggiunge un seno un'ottava sotto, DRIVE satura l'uscita.

Il filtro è un passa-basso a 12 dB/ottava con risonanza, da 80 Hz a 20 kHz, aperto dall'inviluppo (FILT ENV).

### Il sequencer

- **STEPS** 1-16, **TEMPO** 40-240 BPM, ogni step è una sedicesima.
- Le note sono gradi di una scala (8 scale: cromatica, maggiore, minore, pentatonica minore e maggiore, frigia, minore armonica, esatonale), con tonica (ROOT), estensione (RANGE, 1-4 ottave) e ottava (OCT). Le sequenze memorizzano i gradi, non le note: cambiando scala, tonica o ottava la sequenza si trasporta senza rigenerarla.
- Ogni generazione casuale dà il 25% di probabilità a ogni step di cadere sulla tonica, così la linea ha un centro. È la costante `ROOT_BIAS` in `dsp/bleep.c`.
- I trigger si ridisegnano solo se il tasto nero TRIG è acceso (con la probabilità DENSITY); spento, una nuova sequenza cambia solo le note e tiene i trigger che hai messo tu. Una generazione casuale non produce mai una sequenza muta.
- Gli step oltre la lunghezza restano memorizzati e tornano se allunghi la sequenza.

### Clock e sync esterno

CLOCK = EXTERNAL (pagina SYNC): la bleep machine segue il clock MIDI a 24 ppq e i comandi Start, Continue e Stop. Il primo clock dopo uno Start suona lo step 1. Se il clock arriva da due porte insieme (per esempio USB e TRS), ne segue una sola, quindi non va a velocità doppia.

La FM-1 riceve MIDI solo da USB e dall'ingresso jack da 3,5 mm (servono un adattatore TRS-DIN e il cavo giusto, Type A o Type B). **Verificato dal vivo**: clock e Start/Stop da una drum machine, con adattatore TRS-DIN di tipo A.

I MIDI note-on in ingresso suonano la voce solo se imposti MIDI CH a un canale (default OFF), così le note che la drum machine manda in uscita non fanno suonare la voce per sbaglio.

## Comandi

| Controllo | Funzione |
| --- | --- |
| **SEQ** | nuovo sorteggio dei gruppi accesi sui tasti neri (di partenza: trigger e note; i trigger solo se il tasto nero TRIG è acceso) |
| **HOME + SEQ** | solo nuovi trigger (sempre) |
| **SEL + SEQ** | solo nuove note |
| **ARP** | piccolo ritocco degli stessi gruppi: cambia 1 o 2 step e sposta di poco i parametri del suono (±10 % circa) |
| **REC** / **HOME + REC** | arma la registrazione dei movimenti dei knob (LED acceso, "REC" nell'intestazione) / cancella tutti i movimenti registrati |
| **Tasti bianchi** (16, da sinistra a destra) | accendono e spengono il trigger degli step 1-16 |
| **Tasti neri** (11, da sinistra a destra) | i primi dieci accendono e spengono un gruppo del sorteggio: TRIGGERS, NOTES, ROOT AND SCALE, HARMONICS, TIMBRE MORPH, DECAYS, PITCH ENV, RESONANCE, FILTER ENV, LFO. L'undicesimo è LFO SYNC |
| **PLAY** | start / stop (con HOME: panic, silenzia tutto) |
| **OCT− / OCT+** | ottava −2…+2 |
| **PRESET** | sceglie il motore (ANALOG, WAVESHAPER, MODAL, STRING, KICK, WAVETABLE, HI-HAT) e ne carica i valori di partenza: cambia solo la voce, non la sequenza |
| **ALGORITHM** | cutoff del filtro, su qualsiasi pagina (2 % a scatto) |
| **SELECT** | pagina successiva / precedente |
| **EDIT, ENV, FX, LFO, GLO, SEL** | vanno alla pagina MOTORE (EDIT ancora: VOICE), INVILUPPI, FILTRO (FX ancora: DELAY, poi REVERB), LFO, SEQUENCER (GLO ancora: SYNC e MIDI), SCALA |
| **K1-K4** | i quattro parametri della pagina |
| **SAVE** / **HOME + SAVE** | salva / carica lo slot (4 slot, sequenza e suono); lo slot 1 si carica all'accensione |
| **HOME + ALGORITHM** | sceglie lo slot |

LED dei tasti bianchi: acceso = trigger attivo; durante il play lo step corrente si inverte (un trigger acceso si spegne, uno spento si accende). LED dei tasti neri: acceso = gruppo nel sorteggio (l'ultimo: LFO sincronizzato). I gruppi attivi si salvano con lo slot. Il cutoff non è mai nel sorteggio: lo regola l'encoder ALGORITHM. Il LED di SAVE acceso = modifiche non salvate.

### Pagine

| Pagina | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- |
| MOTORE (nome del motore in alto) | HARMONICS | TIMBRE | MORPH | AMP DECAY |
| VOICE | TIMBRE ENV | MORPH ENV | SUB | DRIVE |
| INVILUPPI | AMP DECAY | MOD DECAY | PITCH ENV | PITCH DEC |
| FILTRO | CUTOFF | RESONANCE | FILT ENV | LEVEL |
| LFO | RATE (0,05-40 Hz) | DEPTH | SHAPE | DEST |
| SEQUENCER | STEPS | TEMPO | DENSITY | TRIGGERS |
| SCALA | ROOT | SCALE | RANGE | OCTAVE |
| DELAY | WET | TYPE (MONO, STEREO, PING PONG, ECHO) | TIME (1/16…1/2, sincronizzato) | FEEDBACK |
| REVERB | WET | DEPTH (SPRING, HALL, BIG HALL) | DECAY | TONE |
| SYNC, MIDI | CLOCK | MIDI CH | | |

**LFO**: forme SINE, TRIANGLE, SAW, SQUARE, S&H. Destinazioni: CUTOFF, RESO, TIMBRE, MORPH, HARMONICS, DRIVE, PITCH (profondità al quadrato: i valori bassi danno un vibrato), DECAY, LEVEL (tremolo). Con LFO SYNC spento l'LFO gira libero (0,05-40 Hz) e riparte da zero a ogni PLAY. Con LFO SYNC acceso un ciclo dura un numero intero di step, seguendo il tempo o il clock esterno: RATE sceglie tra 1/2, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32 e 64 step.

## REC: registrare i movimenti dei knob

1. Premi **PLAY**, poi **REC** (il LED si accende).
2. Gira K1-K4 della pagina corrente o ALGORITHM (cutoff): il valore viene scritto nello step che sta suonando e continua a seguire il knob finché REC resta armato.
3. Premi di nuovo **REC** per fermare: il movimento viene riprodotto in loop con il pattern, con transizione dolce tra uno step e l'altro.
4. Riregistrare lo stesso parametro sovrascrive la sua corsia. Le corsie sono 6: la settima prende il posto della più vecchia.
5. **HOME + REC** cancella tutto. Le corsie si salvano e richiamano con lo slot (SAVE).

Un parametro con una corsia segue la corsia: per muoverlo a mano senza registrare, cancella con HOME + REC. Si registrano solo i parametri continui (non motore, scala, step, tempo, clock, MIDI).

## Cosa manca (per scelta, o ancora da fare)

- Probabilità o accento per step, e timbro diverso per step (parameter lock).
- CC MIDI per i parametri.
- Oversampling: gli oscillatori di Plaits sono a banda limitata (PolyBLEP), ma ad altissime note può esserci un po' di aliasing nel waveshaper.

## Come si costruisce

Vedi la sezione *Build* sopra: clona questo repository, clona fm1-base in `base/`, prepara il toolchain (README di fm1-base),
poi `python3 base/tools/build.py .` e `fm1_install.py`. Se vuoi tornare al firmware originale usa la pagina
"Back to the stock firmware" dell'installer di fm1-base.

Gli slot salvati usano gli stessi offset di flash degli altri firmware su questa base: installare uno sopra l'altro può cancellare i suoi slot. Con la 0.4 il formato degli slot è cambiato: gli slot salvati con la 0.3 non si caricano più.
