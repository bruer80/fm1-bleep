/* BLEEP FM1: the app. Part of the unity build (device/unity.c, host/plat_host.c), after the platform:
 * gfx.c and announce.c are in scope.
 *
 *   SEQ          new random sequence: the groups lit on the black keys
 *   HOME+SEQ     new triggers only (always)         SEL+SEQ  new notes only
 *   ARP          mutate one or two steps            REC  all steps on        HOME+REC  all steps off
 *   white keys   tap: toggle the trigger of step 1-16     hold + K1-K4: that step's decay, cutoff, velocity, note     black keys: the groups SEQ draws, LFO sync (last)
 *   PLAY         start / stop (HOME+PLAY: panic)    OCT- / OCT+  octave
 *   EDIT ENV FX LFO GLO SEL  pages     SELECT  page     ALGORITHM  filter cutoff     PRESET  sound engine
 *   K1-K4        the page's four parameters         SAVE  save slot    HOME+SAVE  recall slot    HOME+ALGORITHM  slot */

static Bleep synth;
static Fx fx;
static int16_t fx_dl[2][FX_DL_N] PLAT_POOL;            /* the delay lines and the reverb's: the pool RAM (336 KB; 176 KB here) */
static float fx_rv[FX_RV_N] PLAT_POOL;
static const uint8_t BLACK_K[11] = PLAT_BLACK_KEYS;
/* the black keys, left to right: the groups a random draw touches (RG_*), then the LFO's sync switch */
static const uint32_t BLACK_G[10] = {RG_TRIG, RG_NOTE, RG_SCALE, RG_OSCR, RG_OSCI, RG_DEC, RG_PENV, RG_RESO, RG_FENV, RG_LFO};
static const char *const BLACK_NAME[11] = {"TRIGGERS", "NOTES", "ROOT AND SCALE", "HARMONICS", "TIMBRE MORPH", "DECAYS", "PITCH ENV",
                                           "RESONANCE", "FILTER ENV", "LFO", "LFO SYNC"};
static const uint8_t WHITE_K[BL_STEPS] = PLAT_WHITE_KEYS;     /* step n -> the n-th white key, left to right */
static BleepProject disk_project;

enum { PG_OSC, PG_OSC2, PG_ENV, PG_FILTER, PG_DELAY, PG_REVERB, PG_LFO, PG_SEQ, PG_SCALE, PG_SYNC, NPAGES };
static const char *const page_names[NPAGES] = {"ENGINE", "VOICE", "ENVELOPES", "FILTER", "DELAY", "REVERB", "LFO", "SEQUENCER", "SCALE",
                                               "SYNC, MIDI"};
/* the first page carries the name of the engine that is playing */
static const char *page_title(int pg);
static const int8_t page_params[NPAGES][4] = {
    {P_HARM, P_TIMBRE, P_MORPH, P_ADEC},
    {P_TENV, P_MENV, P_SUB, P_DRIVE},
    {P_ADEC, P_MDEC, P_PENV, P_PDEC},
    {P_CUTOFF, P_RESO, P_FENV, P_LEVEL},
    {P_DL_WET, P_DL_TYPE, P_DL_TIME, P_DL_FB},
    {P_RV_WET, P_RV_TYPE, P_RV_DECAY, P_RV_TONE},
    {P_LFO_RATE, P_LFO_DEPTH, P_LFO_SHAPE, P_LFO_TARGET},
    {P_STEPS, P_TEMPO, P_DENSITY, -1},
    {P_ROOT, P_SCALE, P_RANGE, P_OCT},
    {P_CLOCK, P_MIDICH, -1, -1},
};

static const char *page_title(int pg) { return pg == PG_OSC ? pl_engine_name[(int)synth.project.p[P_ENGINE]] : page_names[pg]; }

static struct {
    uint32_t keys, buttons, last_draw;
    uint32_t held, edited;                         /* white keys down (a bit per step); of those, the ones a knob has edited */
    int page, preset, slot, dirty, redraw;
    int last_pos, last_playing, last_alive;
    char msg[2][24];
    uint32_t msg_until;
} ui;

/* ----------------------------------------------------------------- text --- */
static void bl_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}
static void bl_int(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    ui.redraw = 1;
    if (ann_on()) {
        t[0] = 0;
        bl_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            bl_cat(t, " ");
            bl_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}
void app_redraw(void) { ui.redraw = 1; }

/* a parameter's value as the screen shows it */
static void value_text(int id, char *t)
{
    float v = synth.project.p[id];
    int iv = (int)v;
    t[0] = 0;
    if (id == P_LFO_RATE && synth.project.p[P_LFO_SYNC] > 0.5f) {      /* synced: a cycle is so many steps */
        float c = bleep_lfo_cycle(v);
        if (c < 1.0f) {
            bl_cat(t, "1/2 STEP");
        } else {
            bl_int((int32_t)c, t);
            bl_cat(t, " STEPS");
        }
        return;
    }
    switch (id) {
    case P_ENGINE: bl_cat(t, pl_engine_name[iv]); break;
    case P_DL_TYPE: bl_cat(t, fx_dtype_name[iv]); break;
    case P_DL_TIME: bl_cat(t, fx_div_name[iv]); break;
    case P_RV_TYPE: bl_cat(t, fx_rtype_name[iv]); break;
    case P_LFO_TARGET: bl_cat(t, bleep_target_name[iv]); break;
    case P_LFO_SHAPE: bl_cat(t, bleep_shape_name[iv]); break;
    case P_SCALE: bl_cat(t, bleep_scale_name[iv]); break;
    case P_ROOT: bl_cat(t, bleep_note_name[iv]); break;
    case P_CLOCK: bl_cat(t, iv == CLK_INT ? "INTERNAL" : "EXTERNAL"); break;
    case P_MIDICH:
        if (iv == 0)
            bl_cat(t, "OFF");
        else
            bl_int(iv, t);
        break;
    case P_OCT:
        if (iv > 0)
            bl_cat(t, "+");
        bl_int(iv, t + (iv > 0 ? 1 : 0));
        break;
    case P_STEPS:
    case P_TEMPO:
    case P_RANGE: bl_int(iv, t); break;
    default:
        bl_int((int32_t)(v * 100.0f + 0.5f), t);
        bl_cat(t, "%");
        break;
    }
}

/* ---------------------------------------------------------------- audio --- */
static volatile uint32_t rx_all[NPORTS], rx_clk[NPORTS];     /* MIDI packets in, per port (USB, BLE, TRS), clocks among them */
static volatile uint8_t rx_last[NPORTS];
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    float tmp[128], fl[128], fr[128];
    static float gain_now;
    FxParams fp;
    float gain = (float)master_q12 / 4096.0f * 8300000.0f;
    uint32_t pkt, off = 0, i;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        if (port >= 0 && port < (int)NPORTS) {         /* what arrives, for the SYNC page: raw count per port, clocks, last byte */
            rx_all[port]++;
            if (((pkt >> 8) & 0xFFu) == 0xF8u)
                rx_clk[port]++;
            rx_last[port] = (uint8_t)(pkt >> 8);
        }
        bleep_midi(&synth, (uint8_t)(pkt >> 8), (uint8_t)(pkt >> 16), (uint8_t)(pkt >> 24), port);
    }
    while (off < n) {
        uint32_t block = n - off > 128u ? 128u : n - off;
        bleep_process(&synth, tmp, block);
        fp.dl_wet = synth.project.p[P_DL_WET];
        fp.dl_type = (int)synth.project.p[P_DL_TYPE];
        fp.dl_time = (int)synth.project.p[P_DL_TIME];
        fp.dl_fb = synth.project.p[P_DL_FB];
        fp.rv_wet = synth.project.p[P_RV_WET];
        fp.rv_type = (int)synth.project.p[P_RV_TYPE];
        fp.rv_decay = synth.project.p[P_RV_DECAY];
        fp.rv_tone = synth.project.p[P_RV_TONE];
        fp.step_samples = bleep_step_samples(&synth);
        fx_process(&fx, &fp, tmp, fl, fr, block);
        for (i = 0; i < block; i++) {
            gain_now += (gain - gain_now) * 0.004f;       /* ~5 ms: turning MASTER does not click */
            lr[2u * (off + i)] = (int32_t)(fl[i] * gain_now);
            lr[2u * (off + i) + 1u] = (int32_t)(fr[i] * gain_now);
        }
        off += block;
    }
}
void app_panic(void) { bleep_panic(&synth); }

/* ---------------------------------------------------------------- project --- */
static void load_slot(int announce)
{
    int size = plat_store_load((uint32_t)(OBJ_SLOT0 + ui.slot), &disk_project, sizeof disk_project);
    if (size == (int)sizeof disk_project && bleep_project_valid(&disk_project)) {
        uint32_t lock = plat_lock();
        bleep_load(&synth, &disk_project);
        plat_unlock(lock);
        ui.dirty = 0;
        if (announce) {
            char n[4];
            bl_int(ui.slot + 1, n);
            app_say("RECALLED SLOT", n);
        }
    } else if (announce) {
        app_say("SLOT EMPTY", "");
    }
}
static void save_slot(void)
{
    uint32_t lock = plat_lock();
    bleep_save(&synth, &disk_project);
    plat_unlock(lock);
    if (plat_store_save((uint32_t)(OBJ_SLOT0 + ui.slot), &disk_project, sizeof disk_project) == 0) {
        ui.dirty = 0;
        app_say("SAVED SLOT", "");
    } else {
        app_say("SAVE FAILED", "");
    }
}

void app_init(void)
{
    memset(&ui, 0, sizeof ui);
    bleep_init(&synth, 44100.0f);
    fx_init(&fx, 44100.0f, fx_dl[0], fx_dl[1], fx_rv);
    bleep_seed(&synth, plat_ms() * 2654435761u + 0x2545F491u);
    bleep_randomize(&synth, RND_ALL);
    ui.last_pos = -2;
    load_slot(0);                                  /* slot 1 when there is one, else a fresh random sequence */
    ui.redraw = 1;
}

/* ------------------------------------------------------------------ input --- */
static void change_param(int id, int detents)
{
    uint32_t lock;
    float step;
    if (id < 0 || detents == 0)
        return;
    step = bleep_params[id].discrete ? 1.0f : id == P_CUTOFF ? 0.02f : 0.01f;   /* the cutoff: a wider sweep per click */
    lock = plat_lock();
    bleep_set(&synth, id, synth.project.p[id] + step * (float)detents);
    bleep_motion_touch(&synth, id);                /* with REC armed and the pattern playing, the movement is remembered */
    plat_unlock(lock);
    ui.dirty = 1;
    ui.redraw = 1;
}
static void set_param(int id, float v)
{
    uint32_t lock = plat_lock();
    bleep_set(&synth, id, v);
    plat_unlock(lock);
    ui.dirty = 1;
    ui.redraw = 1;
}
static void stir(void)                             /* a person's timing is the best randomness the box has */
{
    bleep_seed(&synth, synth.rng ^ (plat_ms() * 2654435761u));
}

static void panel_input(void)
{
    uint32_t keys = plat_keys(), buttons = plat_buttons(), rise = buttons & ~ui.buttons, lock;
    int shift = (int)((buttons >> B_HOME) & 1u), sel = (int)((buttons >> B_SEL) & 1u), i, d;
    char t[24];

    if (rise & (1u << B_EDIT)) ui.page = ui.page == PG_OSC ? PG_OSC2 : PG_OSC;     /* pressed again: the second page */
    if (rise & (1u << B_ENV)) ui.page = PG_ENV;
    if (rise & (1u << B_FX)) ui.page = ui.page == PG_FILTER ? PG_DELAY : ui.page == PG_DELAY ? PG_REVERB : PG_FILTER;    /* FX again: delay, then reverb */
    if (rise & (1u << B_LFO)) ui.page = PG_LFO;
    if (rise & (1u << B_GLO)) ui.page = ui.page == PG_SEQ ? PG_SYNC : PG_SEQ;
    if (rise & (1u << B_SEL)) ui.page = PG_SCALE;

    if (rise & (1u << B_SEQ)) {                    /* a new draw of whatever the black keys have lit */
        lock = plat_lock();
        stir();
        if (shift) {
            bleep_randomize(&synth, RND_TRIGS);
            app_say("NEW TRIGGERS", "");
        } else if (sel) {
            bleep_randomize(&synth, RND_NOTES);
            app_say("NEW NOTES", "");
        } else if (synth.project.scope & RG_ALL) {
            bleep_randomize_scope(&synth, synth.project.scope);
            app_say(synth.project.scope & ~(uint32_t)(RG_TRIG | RG_NOTE) ? "NEW DRAW" : "NEW SEQUENCE", "");
        } else {
            app_say("NO GROUP ON", "BLACK KEYS");
        }
        plat_unlock(lock);
        ui.dirty = 1;
    }
    if (rise & (1u << B_ARP)) {                    /* a small move in the same groups */
        lock = plat_lock();
        stir();
        bleep_nudge_scope(&synth, synth.project.scope);
        plat_unlock(lock);
        ui.dirty = 1;
        app_say("MUTATE", "");
    }
    if (rise & (1u << B_REC)) {                    /* arm the recording of knob movements; HOME+REC forgets them all */
        lock = plat_lock();
        if (shift)
            bleep_motion_clear(&synth);
        else
            bleep_rec(&synth, !synth.rec);
        plat_unlock(lock);
        if (shift) {
            ui.dirty = 1;
            app_say("MOTION CLEARED", "");
        } else {
            app_say(synth.rec ? "REC ARMED" : "REC OFF", synth.rec ? "TURN KNOBS WHILE PLAYING" : "");
        }
        ui.redraw = 1;
    }
    if (rise & (1u << B_PLAY)) {
        lock = plat_lock();
        if (shift) {
            bleep_panic(&synth);
        } else if (synth.playing) {
            bleep_stop(&synth);
        } else {
            bleep_start(&synth);
        }
        plat_unlock(lock);
        if (shift)
            app_say("PANIC", "");
        else if (synth.playing && synth.project.p[P_CLOCK] == (float)CLK_EXT && !bleep_ext_alive(&synth))
            app_say("WAITING FOR CLOCK", "");
        ui.redraw = 1;
    }
    if (rise & (1u << B_OCTDN)) {
        set_param(P_OCT, synth.project.p[P_OCT] - 1.0f);
        value_text(P_OCT, t);
        app_say("OCTAVE", t);
    }
    if (rise & (1u << B_OCTUP)) {
        set_param(P_OCT, synth.project.p[P_OCT] + 1.0f);
        value_text(P_OCT, t);
        app_say("OCTAVE", t);
    }
    if (rise & (1u << B_SAVE)) {
        if (shift)
            load_slot(1);
        else
            save_slot();
    }

    d = plat_enc(EN_SELECT);
    if (d) {
        ui.page = (ui.page + d % NPAGES + NPAGES) % NPAGES;
        ui.redraw = 1;
        if (ann_on())
            ann_say(page_title(ui.page), 0, ANN_NOW);
    }
    d = plat_enc(EN_ALGO);
    if (d) {
        if (shift) {
            ui.slot = clamp(ui.slot + d, 0, NSLOTS - 1);
            bl_int(ui.slot + 1, t);
            app_say("SLOT", t);
        } else {
            change_param(P_CUTOFF, d);             /* the filter's cutoff, on every page */
            value_text(P_CUTOFF, t);
            app_say("CUTOFF", t);
        }
    }
    d = plat_enc(EN_PRESET);
    if (d) {
        lock = plat_lock();
        ui.preset = ((int)synth.project.p[P_ENGINE] + d % BL_NPRESETS + BL_NPRESETS) % BL_NPRESETS;     /* from the engine now playing: a recalled slot may differ */
        bleep_preset(&synth, ui.preset);
        plat_unlock(lock);
        ui.dirty = 1;
        app_say("PRESET", bleep_preset_name(ui.preset));
    }
    for (i = 0; i < 4; i++) {
        d = plat_enc(EN_K1 + i);
        if (!d)
            continue;
        if (ui.held) {                             /* a white key is down: the knobs edit those steps (decay, cutoff, velocity, note) */
            int st;
            lock = plat_lock();
            for (st = 0; st < BL_STEPS; st++)
                if (ui.held & (1u << st))
                    bleep_step_edit(&synth, st, i, d);
            plat_unlock(lock);
            ui.edited |= ui.held;
            ui.dirty = 1;
            ui.redraw = 1;
        } else {
            change_param(page_params[ui.page][i], d);
        }
    }

    for (i = 0; i < BL_STEPS; i++) {               /* the white keys, left to right: steps 1-16 */
        uint32_t bit = 1u << WHITE_K[i], sb = 1u << i;
        if ((keys & bit) && !(ui.keys & bit)) {    /* down: held (a knob turned meanwhile edits the step) */
            ui.held |= sb;
            ui.edited &= ~sb;
            ui.redraw = 1;
        } else if (!(keys & bit) && (ui.keys & bit)) {
            if ((ui.held & sb) && !(ui.edited & sb)) {     /* up with no edit: a tap, the trigger flips */
                lock = plat_lock();
                bleep_toggle_trig(&synth, i);
                plat_unlock(lock);
                ui.dirty = 1;
            }
            ui.held &= ~sb;
            ui.edited &= ~sb;
            ui.redraw = 1;
        }
    }

    for (i = 0; i < 11; i++) {                     /* the black keys: what a draw touches, and the LFO's sync */
        uint32_t bit = 1u << BLACK_K[i];
        if ((keys & bit) && !(ui.keys & bit)) {
            int on;
            lock = plat_lock();
            if (i < 10) {
                synth.project.scope ^= BLACK_G[i];
                on = (synth.project.scope & BLACK_G[i]) != 0u;
            } else {
                synth.project.p[P_LFO_SYNC] = synth.project.p[P_LFO_SYNC] > 0.5f ? 0.0f : 1.0f;
                on = synth.project.p[P_LFO_SYNC] > 0.5f;
            }
            plat_unlock(lock);
            ui.dirty = 1;
            app_say(BLACK_NAME[i], on ? "ON" : "OFF");
        }
    }

    if (keys != ui.keys || buttons != ui.buttons || rise)
        ui.redraw = 1;
    ui.keys = keys;
    ui.buttons = buttons;
    {
        uint32_t lit = 0, steps = (uint32_t)synth.project.p[P_STEPS];
        int pos = synth.playing ? synth.pos : -1;
        for (i = 0; i < BL_STEPS; i++) {
            uint32_t on = (uint32_t)i < steps && synth.project.step[i].trig;
            if (i == pos)
                on ^= 1u;                          /* the playhead: a lit step goes dark, a dark one lights */
            lit |= on << WHITE_K[i];               /* the LED of the step's white key */
        }
        for (i = 0; i < 10; i++)                   /* the black keys: lit groups, and the LFO's sync */
            lit |= ((synth.project.scope & BLACK_G[i]) ? 1u : 0u) << BLACK_K[i];
        lit |= (synth.project.p[P_LFO_SYNC] > 0.5f ? 1u : 0u) << BLACK_K[10];
        plat_glow(1);
        plat_leds((synth.playing ? 1u << B_PLAY : 0u) | (synth.rec ? 1u << B_REC : 0u) | (ui.dirty ? 1u << B_SAVE : 0u), lit);
    }
}
void app_input_only(void) { panel_input(); }

/* ------------------------------------------------------------------ cover --- */
/* the boot screen: the name over bubbles, like sparkling water, drawn in four strips */
static void splash_bubble(int cx, int cy, int r, int oy)
{
    const uint16_t ring = r > 6 ? RGB(88, 128, 150) : RGB(62, 92, 110), glint = RGB(170, 210, 230);
    int x, y;
    for (y = cy - r; y <= cy + r; y++) {
        int yy = y - oy;
        if (yy < 0 || yy >= 60)                    /* this strip only */
            continue;
        for (x = cx - r; x <= cx + r; x++) {
            int d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
            if (d2 <= r * r && d2 > (r - 1) * (r - 1) + (r > 7 ? 0 : 1))
                cv_pset(x, yy, ring);
        }
    }
    if (r >= 4) {                                  /* the light on the bubble's upper left */
        cv_rect(cx - r / 2 - 1, cy - r / 2 - oy - 1, 2, 2, glint);
    }
}

static void splash_scene(int oy)
{
    uint32_t seed = 0x2F6E2B1u;
    int i, w;
    for (i = 0; i < 44; i++) {                     /* a fixed scatter: the same every boot; bigger ones higher up, as bubbles rise */
        int x, y, r;
        seed = seed * 1664525u + 1013904223u;
        x = (int)((seed >> 8) % 240u);
        seed = seed * 1664525u + 1013904223u;
        y = (int)((seed >> 8) % 250u);
        seed = seed * 1664525u + 1013904223u;
        r = 2 + (int)((seed >> 8) % 3u) + (250 - y) / 38;
        splash_bubble(x, y, r, oy);
    }
    w = text_w(&FONT_M, "BRUER");
    cv_text((240 - w) / 2, 80 - oy, &FONT_M, "BRUER", RGB(236, 226, 204));
    w = text_w(&FONT_L, "BLEEPY");
    cv_text((240 - w) / 2, 110 - oy, &FONT_L, "BLEEPY", RGB(255, 190, 60));
}

void app_splash(void)
{
    int y;
    for (y = 0; y < 240; y += 60) {
        cv_begin(240, 60, C_BLACK);
        splash_scene(y);
        cv_blit(0, (uint32_t)y);
    }
#ifdef FM1_TICKS_PER_US               /* on the device only: hold the cover so it can be read (not in the simulator) */
    {
        int i;
        for (i = 0; i < 25; i++) {    /* 25 x 100 ms = 2.5 s, feeding the watchdog */
            fm1_wdt_feed();
            fm1_delay_ms(100);
        }
        fm1_wdt_feed();
    }
#endif
}

/* ----------------------------------------------------------------- screen --- */
static void draw_header(void)
{
    char t[24];
    uint32_t now = plat_ms();
    int ext = synth.project.p[P_CLOCK] == (float)CLK_EXT;
    cv_begin(240, 32, C_BLACK);
    if (now < ui.msg_until) {
        int32_t x = cv_text(10, 6, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], C_HI);
    } else {
        int32_t x = cv_text(10, 6, &FONT_B, "BLEEP", C_WHITE);
        if (synth.playing && ext && !bleep_ext_alive(&synth))
            cv_text(x + 10, 10, &FONT_XS, "WAIT CLK", C_WHITE);
        else
            cv_text(x + 10, 10, &FONT_XS, synth.playing ? "PLAY" : "STOP", synth.playing ? C_HI : C_GRAY);
        if (synth.rec)
            cv_text(x + (ext ? 84 : 56), 10, &FONT_XS, "REC", C_HI);
        if (ext)
            cv_text(x + 56, 10, &FONT_XS, "EXT", bleep_ext_alive(&synth) ? C_HI : C_DIM);
        if (!ext)
            bl_int((int32_t)synth.project.p[P_TEMPO], t);
        else if (bleep_ext_alive(&synth)) {               /* the external clock's tempo, not the internal one */
            static int shown;
            float v = bleep_ext_bpm(&synth);
            if (shown == 0 || v - (float)shown > 0.8f || (float)shown - v > 0.8f)     /* it changes only when it really moved */
                shown = (int)(v + 0.5f);
            bl_int(shown, t);
        }
        else {
            t[0] = '-'; t[1] = '-'; t[2] = 0;
        }
        x = 232 - text_w(&FONT_B, t) - 26;
        cv_text(x, 6, &FONT_B, t, C_HI);
        cv_text(x + text_w(&FONT_B, t) + 4, 10, &FONT_XS, "BPM", C_GRAY);
    }
    cv_blit(0, 0);
}

static void draw_step_body(void)
{
    static const char *const label[NSL] = {"DECAY", "CUTOFF", "VELOCITY", "NOTE"};
    char t[24];
    int i, st = 0, n = 0, v;
    for (i = 0; i < BL_STEPS; i++)
        if (ui.held & (1u << i)) {
            if (!n)
                st = i;
            n++;
        }
    cv_begin(240, 144, C_BLACK);
    t[0] = 0;
    bl_cat(t, "STEP ");
    bl_int(st + 1, t + 5);
    if (n > 1)
        bl_cat(t, " AND MORE");
    cv_text(8, 0, &FONT_XS, t, C_GRAY);
    cv_text(232 - text_w(&FONT_XS, "STEP LOCKS"), 0, &FONT_XS, "STEP LOCKS", C_DIM);
    for (i = 0; i < NSL; i++) {
        int x = 8 + (i % 2) * 116, y = 16 + (i / 2) * 46;
        v = bleep_step_value(&synth, st, i);
        t[0] = 0;
        if (i == SL_NOTE) {
            bl_cat(t, bleep_note_name[v % 12]);
            bl_int(v / 12 - 1, t + (t[1] ? 2 : 1));
        } else if (i == SL_VELOCITY) {
            bl_int(v, t);
            bl_cat(t, "%");
        } else {
            if (v > 0)
                bl_cat(t, "+");
            bl_int(v, t + (v > 0 ? 1 : 0));
        }
        cv_text(x, y, &FONT_XS, label[i], C_GRAY);
        cv_text(x, y + 14, &FONT_B, t, (i == SL_NOTE || v != (i == SL_VELOCITY ? 100 : 0)) ? C_HI : C_WHITE);
    }
    cv_text(8, 112, &FONT_XS, "TURN K1-K4 TO EDIT; TAP TO TOGGLE", C_DIM);
    cv_blit(0, 36);
}

static void draw_body(void)
{
    char t[24];
    int i;
    if (ui.held) {
        draw_step_body();
        return;
    }
    cv_begin(240, 144, C_BLACK);
    cv_text(8, 0, &FONT_XS, page_title(ui.page), C_GRAY);
    bl_int(ui.page + 1, t);
    bl_cat(t, "/7");
    cv_text(232 - text_w(&FONT_XS, t), 0, &FONT_XS, t, C_DIM);
    for (i = 0; i < 4; i++) {
        int id = page_params[ui.page][i], x = 8 + (i % 2) * 116, y = 16 + (i / 2) * 46;
        if (id < 0)
            continue;
        cv_text(x, y, &FONT_XS, bleep_params[id].name, C_GRAY);
        value_text(id, t);
        cv_text(x, y + 14, &FONT_B, t, C_HI);
    }
    t[0] = 0;
    bl_cat(t, bleep_scale_name[(int)synth.project.p[P_SCALE]]);
    if (ui.page == NPAGES - 1) {                    /* the SYNC page: what the MIDI inputs receive (to find a wiring problem) */
        char n[12];
        t[0] = 0;
        bl_cat(t, "USB ");
        bl_int((int32_t)rx_all[PORT_USB], n);
        bl_cat(t, n);
        bl_cat(t, "  TRS ");
        bl_int((int32_t)rx_all[PORT_TRS], n);
        bl_cat(t, n);
        bl_cat(t, "  CLK ");
        bl_int((int32_t)(rx_clk[PORT_USB] + rx_clk[PORT_TRS]), n);
        bl_cat(t, n);
    }
    cv_text(8, 112, &FONT_XS, t, C_GRAY);
    t[0] = 0;
    bl_cat(t, "SLOT ");
    bl_int(ui.slot + 1, t + 5);
    bl_cat(t, ui.dirty ? " *" : "");
    cv_text(8, 128, &FONT_XS, t, C_GRAY);
    cv_text(120 - text_w(&FONT_XS, "BRUER BLEEPY") / 2, 128, &FONT_XS, "BRUER BLEEPY", C_HI);
    bl_int((int32_t)plat_cpu_pct(), t);
    bl_cat(t, "% CPU");
    cv_text(232 - text_w(&FONT_XS, t), 128, &FONT_XS, t, C_DIM);
    cv_blit(0, 36);
}

static void draw_steps(void)
{
    int i, steps = (int)synth.project.p[P_STEPS], pos = synth.playing ? synth.pos : -1;
    char t[8];
    cv_begin(240, 60, C_BLACK);
    for (i = 0; i < BL_STEPS; i++) {                /* two rows of eight: steps 1-8, then 9-16 */
        int x = 8 + (i % 8) * 28, y = (i / 8) * 30;
        if (i >= steps) {                          /* beyond the length: kept, not played */
            cv_rect(x, y + 4, 24, 4, C_LINE);
            continue;
        }
        cv_rect(x, y, 24, 12, i == pos ? C_WHITE : synth.project.step[i].trig ? C_HI : C_LINE);
        {                                          /* every step shows its note: a ringing note slides toward the next step's */
            int note = bleep_note(&synth, i);
            t[0] = 0;
            bl_cat(t, bleep_note_name[note % 12]);
            bl_int(note / 12 - 1, t + (t[1] ? 2 : 1));
            cv_text(x + 12 - text_w(&FONT_XS, t) / 2, y + 13, &FONT_XS, t,
                    i == pos ? C_WHITE : synth.project.step[i].trig ? C_GRAY : C_DIM);
        }
    }
    cv_blit(0, 180);
}

void app_ui_init(void)
{
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.redraw = 1;
}

void app_frame(void)
{
    uint32_t now = plat_ms();
    int pos = synth.pos, playing = synth.playing, alive = bleep_ext_alive(&synth);
    panel_input();
    ann_tick(now);
    if (ann_on() && ann_where())
        ann_say(page_title(ui.page), 0, ANN_NOW);
    if (pos != ui.last_pos || playing != ui.last_playing || alive != ui.last_alive) {
        ui.last_pos = pos;
        ui.last_playing = playing;
        ui.last_alive = alive;
        ui.redraw = 1;
    }
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw = 1;
    }
    if (ui.redraw || now - ui.last_draw >= 500u) {
        ui.redraw = 0;
        ui.last_draw = now;
        draw_header();
        draw_body();
        draw_steps();
    }
}

#ifdef PLAT_HOST
static int hexd(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "playing")) *got = synth.playing;
    else if (!strcmp(what, "page")) *got = ui.page;
    else if (!strcmp(what, "pos")) *got = synth.pos;
    else if (!strcmp(what, "steps")) *got = (int)synth.project.p[P_STEPS];
    else if (!strcmp(what, "played")) *got = (int)synth.steps_played;
    else if (!strcmp(what, "active")) *got = synth.active;
    else if (!strcmp(what, "dirty")) *got = ui.dirty;
    else if (!strcmp(what, "slot")) *got = ui.slot;
    else if (!strcmp(what, "preset")) *got = (int)synth.project.p[P_ENGINE];
    else if (!strcmp(what, "tempo")) *got = (int)synth.project.p[P_TEMPO];
    else if (!strcmp(what, "tenv")) *got = (int)(synth.project.p[P_TENV] * 100.0f + 0.5f);
    else if (!strcmp(what, "menv")) *got = (int)(synth.project.p[P_MENV] * 100.0f + 0.5f);
    else if (!strcmp(what, "oct")) *got = (int)synth.project.p[P_OCT];
    else if (!strcmp(what, "cutoff")) *got = (int)(synth.project.p[P_CUTOFF] * 100.0f + 0.5f);
    else if (!strncmp(what, "dec", 3) && hexd(what[3]) >= 0) *got = bleep_step_value(&synth, hexd(what[3]), SL_DECAY);
    else if (!strncmp(what, "cut", 3) && hexd(what[3]) >= 0) *got = bleep_step_value(&synth, hexd(what[3]), SL_CUTOFF);
    else if (!strncmp(what, "vel", 3) && hexd(what[3]) >= 0) *got = bleep_step_value(&synth, hexd(what[3]), SL_VELOCITY);
    else if (!strcmp(what, "held")) *got = (int)ui.held;
    else if (!strcmp(what, "scope")) *got = (int)synth.project.scope;
    else if (!strcmp(what, "lfosync")) *got = (int)synth.project.p[P_LFO_SYNC];
    else if (!strcmp(what, "clock")) *got = (int)synth.project.p[P_CLOCK];
    else if (!strcmp(what, "rec")) *got = synth.rec;
    else if (!strcmp(what, "lanes")) {
        int l, n = 0;
        for (l = 0; l < BL_LANES; l++)
            n += synth.project.lane_id[l] >= 0;
        *got = n;
    } else if (!strcmp(what, "alive")) *got = bleep_ext_alive(&synth);
    else if (!strcmp(what, "ntrig")) {
        int s, n = 0;
        for (s = 0; s < BL_STEPS; s++)
            n += synth.project.step[s].trig;
        *got = n;
    } else if (!strncmp(what, "trig", 4) && hexd(what[4]) >= 0) *got = synth.project.step[hexd(what[4])].trig;
    else if (!strncmp(what, "note", 4) && hexd(what[4]) >= 0) *got = bleep_note(&synth, hexd(what[4]));
    else if (!strncmp(what, "param", 5)) *got = (int)(synth.project.p[atoi(what + 5)] * 100.0f + 0.5f);
    else return 0;
    return 1;
}
#endif
