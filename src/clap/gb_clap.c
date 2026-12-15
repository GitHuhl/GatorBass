// gb_clap.c -- GatorBass as a CLAP instrument plugin.
//
// Extensions: audio-ports (one stereo output), note-ports (one input: CLAP notes and MIDI),
// params (every parameter in GB_PARAMS) and state (the same "key=value" text the standalone's
// --preset reads).
//
// Threading: the audio thread owns the instrument (its parameters, gb_inst_params, are only ever written there). The main
// thread sees parameter values through `shown[]` (atomics the audio thread publishes after every
// change) and changes them only through `pending[]` + `pending_flag` (state load, or a host
// setting values while not processing), which the audio thread applies at the top of the next
// process()/flush. So the host's main thread and process() never touch the same plain data.
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <clap/clap.h>

#include "instrument/gb_instrument.h"

#define GB_MAX_PARAMS 128

typedef struct {
    clap_plugin_t plugin;
    const clap_host_t *host;
    GbInstrument *inst;                    // allocated at init (a few MB), never on the audio thread
    _Atomic float shown[GB_MAX_PARAMS];    // published values, indexed like GB_PARAMS
    _Atomic float pending[GB_MAX_PARAMS];  // values to apply (state load)
    _Atomic bool pending_flag;
    bool active;
    // CLAP notes the host started, so it can be told when each one ends (NOTE_END): the note id
    // per key and channel, or -2 when none is open. Audio thread only.
    int32_t note_id[16][128];
    bool note_open[16][128];
    int open_notes;
} GbClap;

static const char *const FEATURES[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER,
                                        CLAP_PLUGIN_FEATURE_STEREO, NULL };
static const clap_plugin_descriptor_t DESC = {
    .clap_version = CLAP_VERSION_INIT,
    .id = "com.githuhl.gatorbass",
    .name = "GatorBass",
    .vendor = "GitHuhl",
    .url = "https://github.com/GitHuhl/GatorBass",
    .manual_url = "",
    .support_url = "",
    .version = "0.1.0",
    .description = "Physically modelled electric bass",
    .features = FEATURES,
};

static int param_index(const GbParamInfo *info) { return (int)(info - GB_PARAMS); }

static void publish_all(GbClap *g) {
    for (int i = 0; i < GB_PARAM_COUNT; i++)
        atomic_store_explicit(&g->shown[i], *gb_param_ptr(gb_inst_params(g->inst), &GB_PARAMS[i]), memory_order_relaxed);
}

// Audio thread (or the main thread while not active): take values handed over by the main thread.
static void apply_pending(GbClap *g) {
    if (!atomic_exchange_explicit(&g->pending_flag, false, memory_order_acq_rel)) return;
    for (int i = 0; i < GB_PARAM_COUNT; i++)
        gb_param_set(gb_inst_params(g->inst), &GB_PARAMS[i], atomic_load_explicit(&g->pending[i], memory_order_relaxed));
    publish_all(g);
}

static void handle_event(GbClap *g, const clap_event_header_t *h) {
    if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
    GbInstrument *inst = g->inst;
    switch (h->type) {
        case CLAP_EVENT_NOTE_ON: {
            const clap_event_note_t *e = (const clap_event_note_t *)h;
            if (e->key >= 0 && e->key < 128) {
                int ch = e->channel >= 0 && e->channel < 16 ? e->channel : 0;
                if (!g->note_open[ch][e->key]) g->open_notes++;
                g->note_open[ch][e->key] = true; g->note_id[ch][e->key] = e->note_id;
            }
            gb_inst_note_on_ch(inst, e->channel, e->key, (int)(e->velocity * 127.0 + 0.5) < 1 ? 1 : (int)(e->velocity * 127.0 + 0.5));
            break;
        }
        case CLAP_EVENT_NOTE_OFF: case CLAP_EVENT_NOTE_CHOKE: {
            const clap_event_note_t *e = (const clap_event_note_t *)h;
            if (e->key < 0) gb_inst_all_notes_off(inst); else gb_inst_note_off_ch_vel(inst, e->channel, e->key, (int)(e->velocity * 127.0 + 0.5));
            break;
        }
        case CLAP_EVENT_MIDI: {
            const clap_event_midi_t *e = (const clap_event_midi_t *)h;
            gb_inst_midi(inst, e->data[0], e->data[1], e->data[2]);
            break;
        }
        case CLAP_EVENT_PARAM_VALUE: {
            const clap_event_param_value_t *e = (const clap_event_param_value_t *)h;
            const GbParamInfo *info = gb_param_by_id(e->param_id);
            if (!info) break;
            gb_param_set(gb_inst_params(inst), info, (float)e->value);
            atomic_store_explicit(&g->shown[param_index(info)], *gb_param_ptr(gb_inst_params(inst), info), memory_order_relaxed);
            break;
        }
        default: break;
    }
}

// --- clap_plugin ---
static bool gb_init(const clap_plugin_t *plugin) {
    GbClap *g = plugin->plugin_data;
    g->inst = gb_inst_new(48000.0f);
    if (!g->inst) return false;
    publish_all(g);
    return true;
}
static void gb_destroy(const clap_plugin_t *plugin) {
    GbClap *g = plugin->plugin_data;
    gb_inst_free(g->inst);
    free(g);
}
static bool gb_activate(const clap_plugin_t *plugin, double sample_rate, uint32_t min_frames, uint32_t max_frames) {
    (void)min_frames; (void)max_frames;
    GbClap *g = plugin->plugin_data;
    apply_pending(g); // process() isn't running yet
    gb_inst_set_sample_rate(g->inst, (float)sample_rate);
    g->active = true;
    return true;
}
static void gb_deactivate(const clap_plugin_t *plugin) { GbClap *g = plugin->plugin_data; g->active = false; apply_pending(g); }
static bool gb_start_processing(const clap_plugin_t *plugin) { (void)plugin; return true; }
static void gb_stop_processing(const clap_plugin_t *plugin) { (void)plugin; }
static void gb_reset(const clap_plugin_t *plugin) {
    GbClap *g = plugin->plugin_data;
    memset(g->note_open, 0, sizeof(g->note_open)); g->open_notes = 0;
    gb_inst_set_sample_rate(g->inst, gb_inst_sample_rate(g->inst));
}

static clap_process_status gb_process(const clap_plugin_t *plugin, const clap_process_t *process) {
    GbClap *g = plugin->plugin_data;
    apply_pending(g);
    uint32_t frames = process->frames_count;
    if (process->audio_outputs_count < 1 || process->audio_outputs[0].channel_count < 2) return CLAP_PROCESS_ERROR;
    float *out_l = process->audio_outputs[0].data32[0], *out_r = process->audio_outputs[0].data32[1];
    memset(out_l, 0, sizeof(float) * frames); memset(out_r, 0, sizeof(float) * frames);

    // Sample-accurate: render up to each event's time, apply it, continue.
    const clap_input_events_t *in = process->in_events;
    uint32_t nev = in ? in->size(in) : 0, ev = 0, pos = 0;
    while (pos < frames) {
        while (ev < nev) {
            const clap_event_header_t *h = in->get(in, ev);
            if (h->time > pos) break;
            handle_event(g, h);
            ev++;
        }
        uint32_t next = frames;
        if (ev < nev) { uint32_t t = in->get(in, ev)->time; if (t < next) next = t; }
        if (next > pos) gb_inst_process(g->inst, out_l + pos, out_r + pos, (int)(next - pos));
        pos = next;
    }
    while (ev < nev) handle_event(g, in->get(in, ev++)); // events stamped at/after the block end

    // Tell the host which of its notes have finished sounding (released and rung out, or moved
    // to another key by legato), so it can end per-note modulation.
    if (g->open_notes > 0 && process->out_events) {
        for (int ch = 0; ch < 16; ch++)
            for (int k = 0; k < 128; k++) {
                if (!g->note_open[ch][k] || gb_inst_key_sounding(g->inst, k)) continue;
                clap_event_note_t e = { { sizeof(e), frames ? frames - 1 : 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_END, 0 },
                                        g->note_id[ch][k], 0, (int16_t)ch, (int16_t)k, 0.0 };
                process->out_events->try_push(process->out_events, &e.header);
                g->note_open[ch][k] = false; g->open_notes--;
            }
    }
    // Strings and resonances ring out on their own; the host may stop calling once the output is quiet.
    return CLAP_PROCESS_CONTINUE_IF_NOT_QUIET;
}

// --- audio-ports / note-ports ---
static uint32_t ap_count(const clap_plugin_t *plugin, bool is_input) { (void)plugin; return is_input ? 0 : 1; }
static bool ap_get(const clap_plugin_t *plugin, uint32_t index, bool is_input, clap_audio_port_info_t *info) {
    (void)plugin;
    if (is_input || index != 0) return false;
    memset(info, 0, sizeof(*info));
    info->id = 0;
    snprintf(info->name, sizeof(info->name), "Output");
    info->channel_count = 2;
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}
static const clap_plugin_audio_ports_t AUDIO_PORTS = { ap_count, ap_get };

static uint32_t np_count(const clap_plugin_t *plugin, bool is_input) { (void)plugin; return is_input ? 1 : 0; }
static bool np_get(const clap_plugin_t *plugin, uint32_t index, bool is_input, clap_note_port_info_t *info) {
    (void)plugin;
    if (!is_input || index != 0) return false;
    memset(info, 0, sizeof(*info));
    info->id = 0;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_MIDI;
    snprintf(info->name, sizeof(info->name), "Notes");
    return true;
}
static const clap_plugin_note_ports_t NOTE_PORTS = { np_count, np_get };

// --- params ---
static uint32_t pr_count(const clap_plugin_t *plugin) { (void)plugin; return (uint32_t)GB_PARAM_COUNT; }
static bool pr_info(const clap_plugin_t *plugin, uint32_t index, clap_param_info_t *info) {
    (void)plugin;
    if (index >= (uint32_t)GB_PARAM_COUNT) return false;
    const GbParamInfo *p = &GB_PARAMS[index];
    memset(info, 0, sizeof(*info));
    info->id = p->id;
    info->flags = CLAP_PARAM_IS_AUTOMATABLE | (p->stepped ? CLAP_PARAM_IS_STEPPED : 0);
    if (p->fmt == GB_FMT_CHOICE) info->flags |= CLAP_PARAM_IS_ENUM;
    snprintf(info->name, sizeof(info->name), "%s", p->name);
    snprintf(info->module, sizeof(info->module), "%s", p->group);
    info->min_value = p->min; info->max_value = p->max; info->default_value = p->def;
    return true;
}
static bool pr_value(const clap_plugin_t *plugin, clap_id id, double *value) {
    GbClap *g = plugin->plugin_data;
    const GbParamInfo *p = gb_param_by_id(id);
    if (!p) return false;
    *value = atomic_load_explicit(&g->shown[param_index(p)], memory_order_relaxed);
    return true;
}
static bool pr_to_text(const clap_plugin_t *plugin, clap_id id, double value, char *out, uint32_t size) {
    (void)plugin;
    const GbParamInfo *p = gb_param_by_id(id);
    if (!p) return false;
    gb_param_format(p, (float)value, out, size);
    return true;
}
static bool pr_from_text(const clap_plugin_t *plugin, clap_id id, const char *text, double *value) {
    (void)plugin;
    const GbParamInfo *p = gb_param_by_id(id);
    float v;
    if (!p || !gb_param_parse(p, text, &v)) return false;
    *value = v;
    return true;
}
static void pr_flush(const clap_plugin_t *plugin, const clap_input_events_t *in, const clap_output_events_t *out) {
    (void)out;
    GbClap *g = plugin->plugin_data;
    // Called on the audio thread while active, the main thread otherwise -- never alongside process().
    apply_pending(g);
    uint32_t n = in ? in->size(in) : 0;
    for (uint32_t i = 0; i < n; i++) {
        const clap_event_header_t *h = in->get(in, i);
        if (h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_PARAM_VALUE) handle_event(g, h);
    }
}
static const clap_plugin_params_t PARAMS = { pr_count, pr_info, pr_value, pr_to_text, pr_from_text, pr_flush };

// --- state ---
static bool st_save(const clap_plugin_t *plugin, const clap_ostream_t *stream) {
    GbClap *g = plugin->plugin_data;
    GbParams snap;
    gb_params_default(&snap);
    for (int i = 0; i < GB_PARAM_COUNT; i++) *gb_param_ptr(&snap, &GB_PARAMS[i]) = atomic_load_explicit(&g->shown[i], memory_order_relaxed);
    char buf[8192];
    size_t len = gb_params_save(&snap, buf, sizeof buf);
    if (len >= sizeof buf) return false;
    size_t done = 0;
    while (done < len) {
        int64_t w = stream->write(stream, buf + done, len - done);
        if (w <= 0) return false;
        done += (size_t)w;
    }
    return true;
}
static bool st_load(const clap_plugin_t *plugin, const clap_istream_t *stream) {
    GbClap *g = plugin->plugin_data;
    char buf[8192];
    size_t len = 0;
    for (;;) {
        if (len >= sizeof buf - 1) return false;
        int64_t r = stream->read(stream, buf + len, sizeof buf - 1 - len);
        if (r < 0) return false;
        if (r == 0) break;
        len += (size_t)r;
    }
    buf[len] = '\0';
    GbParams loaded;
    if (!gb_params_load(&loaded, buf)) return false;
    for (int i = 0; i < GB_PARAM_COUNT; i++) {
        float v = *gb_param_ptr(&loaded, &GB_PARAMS[i]);
        atomic_store_explicit(&g->pending[i], v, memory_order_relaxed);
        atomic_store_explicit(&g->shown[i], v, memory_order_relaxed); // the host sees the loaded values at once
    }
    atomic_store_explicit(&g->pending_flag, true, memory_order_release);
    if (!g->active) apply_pending(g);
    else if (g->host && g->host->request_process) g->host->request_process(g->host); // apply soon even if idle
    return true;
}
static const clap_plugin_state_t STATE = { st_save, st_load };

static const void *gb_get_extension(const clap_plugin_t *plugin, const char *id) {
    (void)plugin;
    if (!strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &AUDIO_PORTS;
    if (!strcmp(id, CLAP_EXT_NOTE_PORTS)) return &NOTE_PORTS;
    if (!strcmp(id, CLAP_EXT_PARAMS)) return &PARAMS;
    if (!strcmp(id, CLAP_EXT_STATE)) return &STATE;
    return NULL;
}
static void gb_on_main_thread(const clap_plugin_t *plugin) { (void)plugin; }

// --- factory / entry ---
static uint32_t fac_count(const clap_plugin_factory_t *f) { (void)f; return 1; }
static const clap_plugin_descriptor_t *fac_desc(const clap_plugin_factory_t *f, uint32_t i) { (void)f; return i == 0 ? &DESC : NULL; }
static const clap_plugin_t *fac_create(const clap_plugin_factory_t *f, const clap_host_t *host, const char *plugin_id) {
    (void)f;
    if (!clap_version_is_compatible(host->clap_version) || strcmp(plugin_id, DESC.id) != 0) return NULL;
    GbClap *g = calloc(1, sizeof(GbClap));
    if (!g) return NULL;
    g->host = host;
    g->plugin = (clap_plugin_t){ .desc = &DESC, .plugin_data = g, .init = gb_init, .destroy = gb_destroy,
        .activate = gb_activate, .deactivate = gb_deactivate, .start_processing = gb_start_processing,
        .stop_processing = gb_stop_processing, .reset = gb_reset, .process = gb_process,
        .get_extension = gb_get_extension, .on_main_thread = gb_on_main_thread };
    return &g->plugin;
}
static const clap_plugin_factory_t FACTORY = { fac_count, fac_desc, fac_create };

static bool entry_init(const char *path) { (void)path; return true; }
static void entry_deinit(void) {}
static const void *entry_get_factory(const char *id) { return strcmp(id, CLAP_PLUGIN_FACTORY_ID) == 0 ? &FACTORY : NULL; }

CLAP_EXPORT const clap_plugin_entry_t clap_entry = { CLAP_VERSION_INIT, entry_init, entry_deinit, entry_get_factory };
