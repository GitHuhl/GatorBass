// test_clap.c -- loads the built gatorbass.clap through its real CLAP entry point, as a host would:
// descriptor and extensions, every parameter's info and text round trip, notes (CLAP note events
// and raw MIDI) at exact sample offsets, a parameter change event, and state save/load into a
// fresh instance. Usage: test_clap <gatorbass.clap>
#include <dlfcn.h>
#include <stdlib.h>

#include <clap/clap.h>
#include "test_common.h"

#define SR 44100
#define BS 512

static const void *host_ext(const clap_host_t *h, const char *id) { (void)h; (void)id; return NULL; }
static void host_noop(const clap_host_t *h) { (void)h; }
static const clap_host_t HOST = { CLAP_VERSION_INIT, NULL, "gatorbass-tests", "", "", "1", host_ext, host_noop, host_noop, host_noop };

typedef struct { union { clap_event_header_t h; clap_event_note_t note; clap_event_midi_t midi; clap_event_param_value_t pv; } e[16]; uint32_t n; } EvList;
static uint32_t ev_size(const clap_input_events_t *l) { return ((const EvList *)l->ctx)->n; }
static const clap_event_header_t *ev_get(const clap_input_events_t *l, uint32_t i) { return &((const EvList *)l->ctx)->e[i].h; }
static int g_end_count, g_end_id = -99, g_end_block = -1, g_block;
static bool ev_push(const clap_output_events_t *l, const clap_event_header_t *e) {
    (void)l;
    if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_NOTE_END) {
        g_end_count++; g_end_id = ((const clap_event_note_t *)e)->note_id; if (g_end_block < 0) g_end_block = g_block;
    }
    return true;
}
static void add_note(EvList *l, uint32_t time, uint16_t type, int key, double vel) {
    clap_event_note_t *e = &l->e[l->n++].note; memset(e, 0, sizeof *e);
    e->header = (clap_event_header_t){ sizeof *e, time, CLAP_CORE_EVENT_SPACE_ID, type, 0 };
    e->note_id = -1; e->port_index = 0; e->channel = 0; e->key = (int16_t)key; e->velocity = vel;
}
static void add_midi(EvList *l, uint32_t time, uint8_t a, uint8_t b, uint8_t c) {
    clap_event_midi_t *e = &l->e[l->n++].midi; memset(e, 0, sizeof *e);
    e->header = (clap_event_header_t){ sizeof *e, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
    e->data[0] = a; e->data[1] = b; e->data[2] = c;
}
static void add_param(EvList *l, uint32_t time, clap_id id, double v) {
    clap_event_param_value_t *e = &l->e[l->n++].pv; memset(e, 0, sizeof *e);
    e->header = (clap_event_header_t){ sizeof *e, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
    e->param_id = id; e->note_id = -1; e->port_index = -1; e->channel = -1; e->key = -1; e->value = v;
}

typedef struct { char buf[16384]; size_t len, pos; } Mem;
static int64_t mem_write(const clap_ostream_t *s, const void *b, uint64_t n) { Mem *m = s->ctx; if (m->len + n > sizeof m->buf) return -1; memcpy(m->buf + m->len, b, n); m->len += n; return (int64_t)n; }
static int64_t mem_read(const clap_istream_t *s, void *b, uint64_t n) { Mem *m = s->ctx; size_t k = m->len - m->pos; if (k > n) k = n; memcpy(b, m->buf + m->pos, k); m->pos += k; return (int64_t)k; }

static const clap_plugin_entry_t *g_entry;
static const clap_plugin_t *make(void) {
    const clap_plugin_factory_t *f = g_entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    const clap_plugin_t *p = f->create_plugin(f, &HOST, f->get_plugin_descriptor(f, 0)->id);
    if (p && !p->init(p)) return NULL;
    return p;
}

static float g_l[SR * 2], g_r[SR * 2];
// Renders `blocks` blocks; `events_at_block` gives events for block b (or NULL).
static void render(const clap_plugin_t *p, int blocks, void (*events)(int b, EvList *l)) {
    float *outs[2];
    clap_audio_buffer_t out = { .data32 = outs, .channel_count = 2 };
    for (int b = 0; b < blocks; b++) {
        outs[0] = g_l + b * BS; outs[1] = g_r + b * BS;
        EvList ev = { .n = 0 };
        if (events) events(b, &ev);
        clap_input_events_t in = { &ev, ev_size, ev_get };
        clap_output_events_t oe = { NULL, ev_push };
        clap_process_t pr = { .steady_time = b * BS, .frames_count = BS, .audio_outputs = &out, .audio_outputs_count = 1, .in_events = &in, .out_events = &oe };
        g_block = b;
        p->process(p, &pr);
    }
}
static void ev_line(int b, EvList *l) {
    if (b == 0) add_note(l, 100, CLAP_EVENT_NOTE_ON, 28, 0.85);             // E1, CLAP note, at sample 100
    if (b == 20) add_midi(l, 7, 0x80, 28, 0);                                // MIDI note off
    if (b == 22) add_midi(l, 0, 0x90, 33, 100);                              // MIDI A1
    if (b == 30) add_param(l, 0, 30, 100.0);                                 // Palm Mute (id 30) to 100
}
static void ev_end(int b, EvList *l) {
    if (b == 0) { add_note(l, 0, CLAP_EVENT_NOTE_ON, 40, 0.9); l->e[l->n - 1].note.note_id = 7; add_param(l, 0, 30, 100.0); }
    if (b == 4) add_note(l, 0, CLAP_EVENT_NOTE_OFF, 40, 0.0);
}
static void ev_offset(int b, EvList *l) { if (b == 0) add_note(l, 300, CLAP_EVENT_NOTE_ON, 40, 0.9); }

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s gatorbass.clap\n", argv[0]); return 2; }
    void *so = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!so) { printf("FAIL clap/load: %s\n", dlerror()); return 1; }
    g_entry = dlsym(so, "clap_entry");
    test_check(g_entry && g_entry->init(argv[1]), "clap/entry", "no usable clap_entry");
    if (!g_entry) return 1;
    const clap_plugin_t *p = make();
    test_check(p != NULL && !strcmp(p->desc->id, "com.githuhl.gatorbass"), "clap/create", "create/init failed");
    if (!p) return 1;
    const clap_plugin_audio_ports_t *ap = p->get_extension(p, CLAP_EXT_AUDIO_PORTS);
    const clap_plugin_note_ports_t *np = p->get_extension(p, CLAP_EXT_NOTE_PORTS);
    const clap_plugin_params_t *pp = p->get_extension(p, CLAP_EXT_PARAMS);
    const clap_plugin_state_t *st = p->get_extension(p, CLAP_EXT_STATE);
    test_check(ap && np && pp && st && ap->count(p, false) == 1 && ap->count(p, true) == 0 && np->count(p, true) == 1,
               "clap/extensions", "audio-ports/note-ports/params/state missing or wrong");

    // Every parameter: unique id, sane range/default, and value -> text -> value round trip.
    uint32_t n = pp->count(p); int bad = 0;
    for (uint32_t i = 0; i < n; i++) {
        clap_param_info_t info; if (!pp->get_info(p, i, &info)) { bad++; continue; }
        for (uint32_t j = 0; j < i; j++) { clap_param_info_t o; pp->get_info(p, j, &o); if (o.id == info.id) bad++; }
        if (!(info.min_value <= info.default_value && info.default_value <= info.max_value)) bad++;
        double v; if (!pp->get_value(p, info.id, &v) || v != info.default_value) bad++;
        double probe = info.min_value + (info.max_value - info.min_value) * 0.25;
        if (info.flags & CLAP_PARAM_IS_STEPPED) probe = round(probe);
        char txt[64]; double back;
        if (!pp->value_to_text(p, info.id, probe, txt, sizeof txt) || !pp->text_to_value(p, info.id, txt, &back)) bad++;
        else if (fabs(back - probe) > (info.max_value - info.min_value) * 0.02 + 1e-6) { bad++; printf("     %s: %g -> \"%s\" -> %g\n", info.name, probe, txt, back); }
    }
    test_check(n >= 30 && bad == 0, "clap/params", "%u params, %d problems", n, bad);

    // Notes and a parameter change, at 44.1 kHz.
    p->activate(p, SR, 1, BS); p->start_processing(p);
    render(p, 60, ev_line);
    float peak = 0; int nonfinite = 0, first = -1;
    for (int i = 0; i < 60 * BS; i++) { if (!isfinite(g_l[i])) nonfinite++; else { if (fabsf(g_l[i]) > peak) peak = fabsf(g_l[i]); if (first < 0 && g_l[i] != 0.0f) first = i; } }
    test_check(nonfinite == 0 && peak > 0.05f && peak < 1.0f && first == 100, "clap/notes", "peak %.3f, %d non-finite, first sound at sample %d (note sent at 100)", peak, nonfinite, first);
    double v; pp->get_value(p, 30, &v);
    double mid = 0, late = 0; for (int i = 25 * BS; i < 29 * BS; i++) mid += g_l[i] * g_l[i]; for (int i = 52 * BS; i < 56 * BS; i++) late += g_l[i] * g_l[i];
    test_check(v == 100.0 && late < mid * 0.01, "clap/param_event", "Palm Mute reads %g after its event; level after %.1f dB", v, 10 * log10(late / mid + 1e-20));
    TestHash h; test_hash_init(&h); test_hash_bytes(&h, g_l, sizeof(float) * 60 * BS); test_hash_print(&h, "clap/render/line_44k");
    p->stop_processing(p); p->deactivate(p);

    // NOTE_END: the host is told once, with its note id, after the released note has rung out.
    p->activate(p, SR, 1, BS); p->start_processing(p);
    render(p, 1, NULL); g_end_count = 0; g_end_id = -99; g_end_block = -1; // ends left over from the last run
    render(p, 160, ev_end);
    test_check(g_end_count == 1 && g_end_id == 7 && g_end_block > 4, "clap/note_end", "%d NOTE_END events, note id %d, first in block %d (released in block 4)", g_end_count, g_end_id, g_end_block);
    p->stop_processing(p); p->deactivate(p);

    // Sample accuracy: a note at sample 300 of a block starts sounding exactly there.
    p->activate(p, SR, 1, BS); p->start_processing(p);
    render(p, 2, ev_offset);
    first = -1; for (int i = 0; i < 2 * BS && first < 0; i++) if (g_l[i] != 0.0f) first = i;
    test_check(first == 300, "clap/sample_accurate", "first sound at sample %d (note at 300)", first);
    p->stop_processing(p); p->deactivate(p);

    // State: save (with Palm Mute 100 from above), load into a fresh instance, compare every value.
    static Mem m; m.len = m.pos = 0;
    clap_ostream_t os = { &m, mem_write };
    bool saved = st->save(p, &os);
    const clap_plugin_t *q = make();
    const clap_plugin_params_t *qp = q->get_extension(q, CLAP_EXT_PARAMS);
    const clap_plugin_state_t *qs = q->get_extension(q, CLAP_EXT_STATE);
    clap_istream_t is = { &m, mem_read };
    bool loaded = qs->load(q, &is);
    int differ = 0;
    for (uint32_t i = 0; i < n; i++) { clap_param_info_t info; pp->get_info(p, i, &info); double a, b2; pp->get_value(p, info.id, &a); qp->get_value(q, info.id, &b2); if (a != b2) differ++; }
    double qm; qp->get_value(q, 30, &qm);
    test_check(saved && loaded && differ == 0 && qm == 100.0, "clap/state", "saved %d loaded %d, %d values differ, Palm Mute %g", saved, loaded, differ, qm);
    q->destroy(q);
    p->destroy(p);
    g_entry->deinit();
    return test_exit_code();
}
