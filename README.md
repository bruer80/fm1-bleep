# BRUER BLEEPY — a bleep machine for the M-VAVE FM-1

Custom firmware that turns the M-VAVE FM-1 pocket synth into a **bleep / hypnotic-techno machine**: a 16-step random
sequencer, a percussive 3-operator FM voice (1 carrier + 2 modulators) with a resonant low-pass filter with feedback and wavefolder, a tempo-synced delay, a reverb, and an
assignable LFO. Made for live use next to a drum machine. Unofficial, independent of M-VAVE.

> **Use at your own risk.** Installing custom firmware is done at your own responsibility. The installer only writes the
> app area; the bootloader (with its USB-MIDI recovery mode) is untouched, and the stock firmware can be restored from the
> "Back to the stock firmware" page of the fm1-base installer. No warranty (see LICENSE).

## Download

Get `bleep-fm1.fwsc` from the [Releases](../../releases) page and install it with fm1-base's installer
(`tools/fm1_install.py`, over USB-MIDI, FM-1 connected), or with the web installer of fm1-base.

## Before you flash

Advice from the r/MVaveFM1 community (see their guide, [Before you flash / if your FM-1 won't boot](https://www.reddit.com/r/MVaveFM1/comments/1xzt2xq/read_this_before_flashing_custom_firmware_or_if/)):
make a full backup first, use only FM-1-compatible firmware with its matching installer, and do not interrupt the update
(keep the installer tab in the foreground, do not unplug the FM-1, do not let the computer sleep). If it will not boot:
hold **PLAY** while powering on for the bootloader recovery menu, or **REC** for Download Mode. If unsure, stop and ask
with your firmware version, installer, OS, cable and the full error message.

## Quick tour

- **White keys** (16): step triggers. Tap = toggle. Hold a white key and turn **K1-K4** to edit that step: decay, cutoff, velocity, note.
- **Black keys** (11): which parameter groups the random draw touches (triggers, notes, scale, ratios, indexes, decays, pitch env,
  resonance, filter env, LFO); the last one switches the LFO between free-running and locked to the clock.
- **SEQ** new random sequence · **ARP** small mutation · **REC** all steps on, **HOME+REC** all off · **SAVE** / **HOME+SAVE** save / recall slot.
- **ALGORITHM encoder** = filter cutoff, on every page. **PRESET** = 6 starting sounds.
- **EDIT** again: a second oscillator page (FEEDBACK, FOLD, SUB, DRIVE). **FX** again: DELAY (wet, type mono / stereo / ping pong / echo, tempo-synced time, feedback), then REVERB (wet, spring / hall / big hall, decay, tone).
- Notes always fill all 16 steps; when a note is still ringing over an untriggered step, the pitch jumps to that step's note (legato, no new attack).
- Clock: internal, or external MIDI clock (24 ppq, Start/Stop/Continue) over USB or the 3.5 mm TRS MIDI input.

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
Engine tests: `cc -O2 -ffp-contract=off -std=c99 -Ibase/include -Idsp dsp/bleep.c tests/test_engine.c -lm -o test_engine && ./test_engine`.

Note: the package identity `id_prefix = "FM-1_7501"` in `fm1.toml` is a development value. Saved slots use the same flash
offsets as other fm1-base firmwares, so installing one over another can erase the other's slots. Status: tested in the
simulator and on one FM-1; external clock sync verified with a drum machine through a Type A TRS adapter.

## License and credits

MPL-2.0 (see `LICENSE`). Built on [fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and
[felucca-bsp](https://github.com/hugelton/felucca-bsp) by Leo Kuroshita, both MPL-2.0 (full credits in fm1-base's CREDITS.md).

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
2. **Voce FM percussiva a 3 operatori**: 1 carrier e 2 modulatori, con filtro passa-basso in uscita.
3. **LFO assegnabile**: 5 forme d'onda, 9 destinazioni.

### La voce

M2 modula M1 e M1 modula il carrier. Sul carrier agiscono poi, nella seconda pagina dell'oscillatore (EDIT premuto due volte):

- **FEEDBACK**: il carrier si rimodula da solo, da sinusoide a dente di sega ruvido; l'effetto è più forte all'attacco (segue MOD DECAY).
- **FOLD**: wavefolder dopo la FM, aggiunge armoniche metalliche.
- **SUB**: una sinusoide un'ottava sotto.
- **DRIVE**: saturazione in uscita (50 % = valore di sempre).

Il carrier suona alla frequenza della nota. I due modulatori hanno un rapporto scelto da una lista di 16 valori (0.25, 0.5, 0.75, 1, 1.41, 1.5, 2, 2.5, 2.76, 3, 3.5, 4, 5, 6, 7, 8: i valori non interi danno suoni metallici da campana) e un indice di modulazione. Un inviluppo di decadimento (MOD DECAY) chiude insieme l'indice e il filtro, un altro (AMP DECAY) il volume, e un inviluppo di pitch (PITCH ENV) fa i "zap" e i colpi di cassa. Ogni nota riparte con le fasi a zero, quindi l'attacco è sempre uguale. Il volume ha una rampa di 0,7 ms contro i click.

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
| **REC** / **HOME + REC** | tutti gli step accesi / tutti spenti (HOME+REC azzera anche i valori per step) |
| **Tasti bianchi** (16, da sinistra a destra) | un tocco accende o spegne il trigger degli step 1-16 (al rilascio). Tenuti premuti, K1-K4 editano quello step: **K1 DECAY**, **K2 CUTOFF** (entrambi come scostamento dal valore globale, -50…+50), **K3 VELOCITY** (10-100 %), **K4 NOTE** (grado di scala). Si possono tenere premuti più tasti e modificarli insieme; se giri un knob il trigger non cambia |
| **Tasti neri** (11, da sinistra a destra) | i primi dieci accendono e spengono un gruppo del sorteggio: TRIGGERS, NOTES, ROOT AND SCALE, RATIOS, INDEXES, DECAYS, PITCH ENV, RESONANCE, FILTER ENV, LFO. L'undicesimo è LFO SYNC |
| **PLAY** | start / stop (con HOME: panic, silenzia tutto) |
| **OCT− / OCT+** | ottava −2…+2 |
| **PRESET** | 6 suoni di partenza (BLEEP, PING, ZAP, BELL, ACID, WOBBLE): cambiano solo la voce, non la sequenza |
| **ALGORITHM** | cutoff del filtro, su qualsiasi pagina (2 % a scatto). |
| **SELECT** | pagina successiva / precedente |
| **EDIT, ENV, FX, LFO, GLO, SEL** | vanno alla pagina OSCILLATORI (EDIT ancora: FEEDBACK, FOLD, SUB, DRIVE), INVILUPPI, FILTRO, LFO, SEQUENCER (GLO ancora: SYNC e MIDI), SCALA |
| **K1-K4** | i quattro parametri della pagina |
| **SAVE** / **HOME + SAVE** | salva nello slot corrente / lo richiama: voce, sequenza, valori per step, gruppi del sorteggio, tempo (4 slot; lo slot 1 si carica all'accensione) |
| **HOME + ALGORITHM** | sceglie lo slot |

LED dei tasti bianchi: acceso = trigger attivo; durante il play lo step corrente si inverte (un trigger acceso si spegne, uno spento si accende). LED dei tasti neri: acceso = gruppo nel sorteggio (l'ultimo: LFO sincronizzato). I gruppi attivi si salvano con lo slot. Il cutoff non è mai nel sorteggio: lo regola l'encoder ALGORITHM. I valori per step si salvano con lo slot; SEQ e ARP non li toccano. Il LED di SAVE acceso = modifiche non salvate.

### Note e legato

La sequenza di note copre sempre tutti e 16 gli step, anche quelli spenti o oltre la lunghezza impostata (lo schermo mostra la nota di ogni step, più scura se il trigger è spento). I trigger decidono solo cosa suona. Se una nota ha ancora coda quando arriva uno step senza trigger, il pitch passa subito alla nota di quello step e l'inviluppo continua, senza nuovo attacco e senza scivolare (legato): più il decay è lungo, più a lungo si sente la nota successiva. Con un decay corto la nota è già finita. Uno step con trigger riparte con il suo attacco.

### Pagine

| Pagina | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- |
| OSCILLATORI | M1 RATIO | M2 RATIO | M1 INDEX | M2 INDEX |
| TIMBRO (EDIT di nuovo) | FEEDBACK | FOLD | SUB | DRIVE |
| INVILUPPI | AMP DECAY | MOD DECAY | PITCH ENV | PITCH DEC |
| FILTRO | CUTOFF | RESONANCE | FILT ENV | LEVEL |
| DELAY (FX di nuovo) | WET | TYPE | TIME | FDBK |
| REVERB (FX ancora) | WET | DEPTH | DECAY | TONE |
| LFO | RATE (0,05-40 Hz) | DEPTH | SHAPE | DEST |
| SEQUENCER | STEPS | TEMPO | DENSITY | |
| SCALA | ROOT | SCALE | RANGE | OCTAVE |
| SYNC, MIDI | CLOCK | MIDI CH | | |

**LFO**: forme SINE, TRIANGLE, SAW, SQUARE, S&H. Destinazioni: CUTOFF, RESO, M1 INDEX, M2 INDEX, M1 RATIO e M2 RATIO (spostano il rapporto fino a mezza ottava: suoni inarmonici che si muovono), PITCH (profondità al quadrato: i valori bassi danno un vibrato), DECAY, LEVEL (tremolo). Con LFO SYNC spento l'LFO gira libero (0,05-40 Hz) e riparte da zero a ogni PLAY. Con LFO SYNC acceso un ciclo dura un numero intero di step, seguendo il tempo o il clock esterno: RATE sceglie tra 1/2, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32 e 64 step.

### Effetti (FX, premuto più volte)

FX porta alla pagina FILTRO, poi DELAY, poi REVERB (e di nuovo FILTRO). L'effetto è stereo e sta dopo la voce.

- **DELAY**: WET, TYPE (MONO; STEREO, con un solo anello di ripetizioni, una seconda presa 11 ms dopo per la larghezza, e le ripetizioni che si abbassano mentre la voce suona; PING PONG; ECHO con ripetizioni più scure e un leggero ondeggiamento), TIME sincronizzato al tempo o al clock esterno (1/16, 1/8, 3/16, 1/4, 3/8, 1/2), FDBK. Se il tempo supera 0,74 s (la lunghezza del buffer) viene dimezzato.
- **REVERB**: WET, DEPTH (SPRING, HALL, BIG HALL), DECAY, TONE. A WET = 0 il riverbero si spegne da solo dopo qualche secondo e non pesa sulla CPU.

Occupano circa 176 KB della RAM grande dell'FM-1. Quando WET è a 0 il suono è identico a prima.

## Cosa manca (per scelta, o ancora da fare)

- Probabilità o accento per step, e timbro diverso per step (parameter lock).
- CC MIDI per i parametri.
- Più di 8 step.
- Oversampling: a note alte e con indici alti la FM può produrre aliasing. L'ho misurato solo in modo grossolano.

## Come si costruisce

Vedi la sezione *Build* sopra: clona questo repository, clona fm1-base in `base/`, prepara il toolchain (README di fm1-base),
poi `python3 base/tools/build.py .` e `fm1_install.py`. Se vuoi tornare al firmware originale usa la pagina
"Back to the stock firmware" dell'installer di fm1-base.
