// gb_standalone.c -- GatorBass as a standalone app.
//
//   gatorbass [--backend pipewire|alsa] [--device NAME] [--no-midi]
//             [--preset FILE] [--set KEY=VALUE ...] [--save-preset FILE]
//             [--render OUT.wav [--seconds N]] [--list-params]
//
// Audio: PipeWire by default (when built with it); if PipeWire can't be reached it falls back to
// ALSA with a warning, and --backend alsa asks for ALSA directly (--device picks the ALSA PCM,
// e.g. "hw:1,0", or the PipeWire target node). MIDI: an ALSA sequencer input port, "GatorBass",
// connected to every MIDI source present at startup; a sequencer that can't be opened only
// warns. MIDI is read on its own thread and handed to the audio thread through a lock-free queue.
// --render plays a built-in demo bass line into a WAV file without any audio or MIDI device.
#include <alsa/asoundlib.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef GB_PIPEWIRE
#define GB_PIPEWIRE 0
#endif
#if GB_PIPEWIRE
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#endif

#include "instrument/gb_instrument.h"

#define SR 48000
#define BLOCK 256

static GbInstrument *g_inst;
static atomic_bool g_quit;

// --- MIDI: sequencer thread -> audio thread, single producer / single consumer ---
typedef struct { unsigned char status, d1, d2; } MidiMsg;
#define MIDI_Q 1024 // power of two
static MidiMsg g_q[MIDI_Q];
static atomic_uint g_q_head, g_q_tail;
static void midi_push(MidiMsg m) {
    unsigned int h = atomic_load_explicit(&g_q_head, memory_order_relaxed);
    if (h - atomic_load_explicit(&g_q_tail, memory_order_acquire) >= MIDI_Q) return; // full: drop
    g_q[h & (MIDI_Q - 1)] = m;
    atomic_store_explicit(&g_q_head, h + 1, memory_order_release);
}
static void midi_drain(void) {
    unsigned int t = atomic_load_explicit(&g_q_tail, memory_order_relaxed);
    unsigned int h = atomic_load_explicit(&g_q_head, memory_order_acquire);
    for (; t != h; t++) {
        MidiMsg m = g_q[t & (MIDI_Q - 1)];
        gb_inst_midi(g_inst, m.status, m.d1, m.d2);
    }
    atomic_store_explicit(&g_q_tail, t, memory_order_release);
}

static snd_seq_t *g_seq;
static int g_port;
// Connects one source port to our input if it is a readable, exported MIDI port.
static bool connect_source(int client, int port) {
    if (client == snd_seq_client_id(g_seq) || client == SND_SEQ_CLIENT_SYSTEM) return false;
    snd_seq_client_info_t *ci; snd_seq_port_info_t *pi;
    snd_seq_client_info_alloca(&ci); snd_seq_port_info_alloca(&pi);
    if (snd_seq_get_any_client_info(g_seq, client, ci) < 0 || snd_seq_get_any_port_info(g_seq, client, port, pi) < 0) return false;
    unsigned int caps = snd_seq_port_info_get_capability(pi);
    if (!(caps & SND_SEQ_PORT_CAP_READ) || !(caps & SND_SEQ_PORT_CAP_SUBS_READ) || (caps & SND_SEQ_PORT_CAP_NO_EXPORT)) return false;
    if (snd_seq_connect_from(g_seq, g_port, client, port) != 0) return false;
    fprintf(stderr, "[midi] connected %s:%s\n", snd_seq_client_info_get_name(ci), snd_seq_port_info_get_name(pi));
    return true;
}
static void *midi_thread(void *arg) {
    (void)arg;
    while (!atomic_load(&g_quit)) {
        snd_seq_event_t *ev = NULL;
        if (snd_seq_event_input_pending(g_seq, 1) <= 0) {
            struct pollfd pfd[4]; int n = snd_seq_poll_descriptors(g_seq, pfd, 4, POLLIN);
            poll(pfd, (nfds_t)n, 100);
            continue;
        }
        if (snd_seq_event_input(g_seq, &ev) < 0 || !ev) continue;
        switch (ev->type) {
            // The channel travels in the status byte (Channel per String mode needs it).
            case SND_SEQ_EVENT_NOTEON:  midi_push((MidiMsg){ (unsigned char)(0x90 | (ev->data.note.channel & 15)), ev->data.note.note, ev->data.note.velocity }); break;
            case SND_SEQ_EVENT_NOTEOFF: midi_push((MidiMsg){ (unsigned char)(0x80 | (ev->data.note.channel & 15)), ev->data.note.note, ev->data.note.velocity }); break;
            case SND_SEQ_EVENT_CONTROLLER: midi_push((MidiMsg){ (unsigned char)(0xB0 | (ev->data.control.channel & 15)), (unsigned char)ev->data.control.param, (unsigned char)ev->data.control.value }); break;
            case SND_SEQ_EVENT_PITCHBEND: { int v = ev->data.control.value + 8192; midi_push((MidiMsg){ (unsigned char)(0xE0 | (ev->data.control.channel & 15)), (unsigned char)(v & 0x7F), (unsigned char)((v >> 7) & 0x7F) }); break; }
            case SND_SEQ_EVENT_CHANPRESS: midi_push((MidiMsg){ (unsigned char)(0xD0 | (ev->data.control.channel & 15)), (unsigned char)ev->data.control.value, 0 }); break;
            // Hot-plug: a keyboard plugged in (or a program started) while we run is connected too.
            case SND_SEQ_EVENT_PORT_START: connect_source(ev->data.addr.client, ev->data.addr.port); break;
            default: break;
        }
    }
    return NULL;
}

static bool midi_open(void) {
    if (snd_seq_open(&g_seq, "default", SND_SEQ_OPEN_INPUT, 0) < 0) return false;
    snd_seq_set_client_name(g_seq, "GatorBass");
    g_port = snd_seq_create_simple_port(g_seq, "Input", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
                                        SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (g_port < 0) return false;
    // Listen to the system announce port so sources that appear later are connected as well.
    snd_seq_connect_from(g_seq, g_port, SND_SEQ_CLIENT_SYSTEM, SND_SEQ_PORT_SYSTEM_ANNOUNCE);
    // Connect every readable MIDI source (keyboards, controllers) present now.
    snd_seq_client_info_t *ci; snd_seq_port_info_t *pi;
    snd_seq_client_info_alloca(&ci); snd_seq_port_info_alloca(&pi);
    snd_seq_client_info_set_client(ci, -1);
    int connected = 0;
    while (snd_seq_query_next_client(g_seq, ci) >= 0) {
        int c = snd_seq_client_info_get_client(ci);
        snd_seq_port_info_set_client(pi, c); snd_seq_port_info_set_port(pi, -1);
        while (snd_seq_query_next_port(g_seq, pi) >= 0)
            if (connect_source(c, snd_seq_port_info_get_port(pi))) connected++;
    }
    if (!connected) fprintf(stderr, "[midi] no MIDI sources yet; any that appear will be connected (or connect one to \"GatorBass:Input\")\n");
    return true;
}

// --- Rendering ---
static void render_block(float *interleaved, int n) {
    static float l[4096], r[4096];
    while (n > 0) {
        int k = n > 4096 ? 4096 : n;
        midi_drain();
        memset(l, 0, sizeof(float) * (size_t)k); memset(r, 0, sizeof(float) * (size_t)k);
        gb_inst_process(g_inst, l, r, k);
        for (int i = 0; i < k; i++) { interleaved[2 * i] = l[i]; interleaved[2 * i + 1] = r[i]; }
        interleaved += 2 * k; n -= k;
    }
}

// --- PipeWire ---
#if GB_PIPEWIRE
static struct pw_main_loop *g_pw_loop;
static struct pw_stream *g_pw_stream;
static atomic_int g_pw_state; // 0 connecting, 1 streaming, -1 failed
static void pw_on_process(void *data) {
    (void)data;
    struct pw_buffer *b = pw_stream_dequeue_buffer(g_pw_stream);
    if (!b) return;
    struct spa_buffer *buf = b->buffer;
    float *dst = buf->datas[0].data;
    if (!dst) { pw_stream_queue_buffer(g_pw_stream, b); return; }
    uint32_t stride = sizeof(float) * 2, n = buf->datas[0].maxsize / stride;
    if (b->requested && b->requested < n) n = (uint32_t)b->requested;
    render_block(dst, (int)n);
    buf->datas[0].chunk->offset = 0; buf->datas[0].chunk->stride = (int32_t)stride; buf->datas[0].chunk->size = n * stride;
    pw_stream_queue_buffer(g_pw_stream, b);
}
static void pw_on_state(void *data, enum pw_stream_state old, enum pw_stream_state state, const char *error) {
    (void)data; (void)old;
    if (state == PW_STREAM_STATE_STREAMING) atomic_store(&g_pw_state, 1);
    if (state == PW_STREAM_STATE_ERROR) { fprintf(stderr, "[pipewire] stream error: %s\n", error ? error : "?"); atomic_store(&g_pw_state, -1); pw_main_loop_quit(g_pw_loop); }
}
static const struct pw_stream_events PW_EVENTS = { PW_VERSION_STREAM_EVENTS, .state_changed = pw_on_state, .process = pw_on_process };
static void pw_on_signal(void *data, int sig) { (void)sig; atomic_store(&g_quit, true); pw_main_loop_quit(data); }
static void *pw_watchdog(void *arg) { // a stream that never starts streaming means no usable daemon/sink
    (void)arg;
    for (int i = 0; i < 100 && atomic_load(&g_pw_state) == 0; i++) { struct timespec ts = {0, 20000000}; nanosleep(&ts, NULL); }
    if (atomic_load(&g_pw_state) == 0) { atomic_store(&g_pw_state, -1); pw_main_loop_quit(g_pw_loop); }
    return NULL;
}
// Runs until Ctrl-C. Returns false if PipeWire couldn't be used at all.
static bool run_pipewire(int argc, char **argv, const char *device) {
    pw_init(&argc, &argv);
    g_pw_loop = pw_main_loop_new(NULL);
    if (!g_pw_loop) return false;
    struct pw_properties *props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback",
        PW_KEY_MEDIA_ROLE, "Production", PW_KEY_NODE_LATENCY, "256/48000", NULL);
    if (device && device[0]) pw_properties_set(props, PW_KEY_TARGET_OBJECT, device);
    g_pw_stream = pw_stream_new_simple(pw_main_loop_get_loop(g_pw_loop), "GatorBass", props, &PW_EVENTS, NULL);
    if (!g_pw_stream) { pw_main_loop_destroy(g_pw_loop); return false; }
    uint8_t pod_buf[1024];
    struct spa_pod_builder pb = SPA_POD_BUILDER_INIT(pod_buf, sizeof pod_buf);
    struct spa_audio_info_raw info = { .format = SPA_AUDIO_FORMAT_F32, .channels = 2, .rate = SR };
    info.position[0] = SPA_AUDIO_CHANNEL_FL; info.position[1] = SPA_AUDIO_CHANNEL_FR;
    const struct spa_pod *params[1] = { spa_format_audio_raw_build(&pb, SPA_PARAM_EnumFormat, &info) };
    if (pw_stream_connect(g_pw_stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
            PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS, params, 1) < 0) {
        pw_stream_destroy(g_pw_stream); pw_main_loop_destroy(g_pw_loop); return false;
    }
    pw_loop_add_signal(pw_main_loop_get_loop(g_pw_loop), SIGINT, pw_on_signal, g_pw_loop);
    pw_loop_add_signal(pw_main_loop_get_loop(g_pw_loop), SIGTERM, pw_on_signal, g_pw_loop);
    pthread_t wd; pthread_create(&wd, NULL, pw_watchdog, NULL);
    fprintf(stderr, "[audio] PipeWire, 48 kHz stereo. Ctrl-C to quit.\n");
    pw_main_loop_run(g_pw_loop);
    pthread_join(wd, NULL);
    bool ok = atomic_load(&g_pw_state) == 1;
    pw_stream_destroy(g_pw_stream); pw_main_loop_destroy(g_pw_loop);
    return ok;
}
#endif

// --- ALSA ---
static void on_signal(int sig) { (void)sig; atomic_store(&g_quit, true); }
static int run_alsa(const char *device) {
    snd_pcm_t *pcm;
    const char *dev = (device && device[0]) ? device : "default";
    int err = snd_pcm_open(&pcm, dev, SND_PCM_STREAM_PLAYBACK, 0);
    if (err < 0) { fprintf(stderr, "[audio] ALSA device '%s' failed to open: %s\n", dev, snd_strerror(err)); return 1; }
    if ((err = snd_pcm_set_params(pcm, SND_PCM_FORMAT_FLOAT_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, SR, 1, 10000)) < 0) {
        fprintf(stderr, "[audio] ALSA '%s': %s\n", dev, snd_strerror(err)); snd_pcm_close(pcm); return 1;
    }
    signal(SIGINT, on_signal); signal(SIGTERM, on_signal);
    fprintf(stderr, "[audio] ALSA '%s', 48 kHz stereo. Ctrl-C to quit.\n", dev);
    float buf[BLOCK * 2];
    while (!atomic_load(&g_quit)) {
        render_block(buf, BLOCK);
        snd_pcm_sframes_t w = snd_pcm_writei(pcm, buf, BLOCK);
        if (w < 0) w = snd_pcm_recover(pcm, (int)w, 1);
        if (w < 0) { fprintf(stderr, "[audio] ALSA write failed: %s\n", snd_strerror((int)w)); break; }
    }
    snd_pcm_close(pcm);
    return 0;
}

// --- Offline render of a demo line ---
static void put_u32(FILE *f, unsigned int v) { unsigned char b[4] = { v & 255, (v >> 8) & 255, (v >> 16) & 255, (v >> 24) & 255 }; fwrite(b, 1, 4, f); }
static void put_u16(FILE *f, unsigned int v) { unsigned char b[2] = { v & 255, (v >> 8) & 255 }; fwrite(b, 1, 2, f); }
static int render_wav(const char *path, double seconds) {
    // A two-bar line in E: root notes, a hammer-on, an octave, a slide down to A.
    static const struct { double t; int on; int note; int vel; } line[] = {
        {0.00,1,28,110},{0.20,0,28,0},{0.25,1,28,90},{0.45,0,28,0},{0.50,1,40,105},{0.60,1,43,95},{0.75,0,43,0},{0.75,0,40,0},
        {1.00,1,31,110},{1.20,0,31,0},{1.25,1,33,100},{1.40,1,35,90},{1.55,0,35,0},{1.55,0,33,0},{1.75,1,28,115},{2.40,0,28,0},
    };
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "can't write %s: %s\n", path, strerror(errno)); return 1; }
    unsigned int frames = (unsigned int)(seconds * SR), data = frames * 2 * 4;
    fwrite("RIFF", 1, 4, f); put_u32(f, 36 + data); fwrite("WAVEfmt ", 1, 8, f);
    put_u32(f, 16); put_u16(f, 3); put_u16(f, 2); put_u32(f, SR); put_u32(f, SR * 8); put_u16(f, 8); put_u16(f, 32);
    fwrite("data", 1, 4, f); put_u32(f, data);
    float buf[BLOCK * 2];
    size_t e = 0, nline = sizeof line / sizeof line[0];
    for (unsigned int pos = 0; pos < frames; pos += BLOCK) {
        double t = (double)pos / SR;
        while (e < nline && line[e].t <= t) { if (line[e].on) gb_inst_note_on(g_inst, line[e].note, line[e].vel); else gb_inst_note_off(g_inst, line[e].note); e++; }
        int n = (int)((frames - pos) < BLOCK ? frames - pos : BLOCK);
        render_block(buf, n);
        fwrite(buf, sizeof(float), (size_t)n * 2, f);
    }
    fclose(f);
    fprintf(stderr, "wrote %s (%.1f s)\n", path, seconds);
    return 0;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)len + 1);
    if (buf && fread(buf, 1, (size_t)len, f) != (size_t)len) { free(buf); buf = NULL; }
    if (buf) buf[len] = '\0';
    fclose(f);
    return buf;
}

static void usage(void) {
    fprintf(stderr, "usage: gatorbass [--backend pipewire|alsa] [--device NAME] [--no-midi]\n"
                    "                 [--preset FILE] [--set KEY=VALUE ...] [--save-preset FILE]\n"
                    "                 [--render OUT.wav [--seconds N]] [--list-params]\n");
}

int main(int argc, char **argv) {
    const char *backend = GB_PIPEWIRE ? "pipewire" : "alsa", *device = NULL, *render = NULL, *save = NULL;
    double seconds = 3.0;
    bool no_midi = false;
    g_inst = gb_inst_new((float)SR);
    if (!g_inst) { fprintf(stderr, "out of memory\n"); return 1; }
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--backend") && i + 1 < argc) backend = argv[++i];
        else if (!strcmp(a, "--device") && i + 1 < argc) device = argv[++i];
        else if (!strcmp(a, "--no-midi")) no_midi = true;
        else if (!strcmp(a, "--render") && i + 1 < argc) render = argv[++i];
        else if (!strcmp(a, "--seconds") && i + 1 < argc) seconds = atof(argv[++i]);
        else if (!strcmp(a, "--save-preset") && i + 1 < argc) save = argv[++i];
        else if (!strcmp(a, "--preset") && i + 1 < argc) {
            char *text = read_file(argv[++i]);
            if (!text || !gb_params_load(gb_inst_params(g_inst), text)) { fprintf(stderr, "can't load preset %s\n", argv[i]); free(text); return 2; }
            free(text);
        } else if (!strcmp(a, "--set") && i + 1 < argc) {
            char kv[160]; snprintf(kv, sizeof kv, "%s", argv[++i]);
            char *eq = strchr(kv, '=');
            const GbParamInfo *info = eq ? (*eq = '\0', gb_param_by_key(kv)) : NULL;
            float v;
            if (!info || !gb_param_parse(info, eq + 1, &v)) { fprintf(stderr, "bad --set %s (see --list-params)\n", argv[i]); return 2; }
            gb_param_set(gb_inst_params(g_inst), info, v);
        } else if (!strcmp(a, "--list-params")) {
            for (int k = 0; k < GB_PARAM_COUNT; k++) {
                const GbParamInfo *p = &GB_PARAMS[k]; char lo[32], hi[32], def[32];
                gb_param_format(p, p->min, lo, sizeof lo); gb_param_format(p, p->max, hi, sizeof hi); gb_param_format(p, p->def, def, sizeof def);
                printf("%-16s %-22s %-11s %s .. %s (default %s)\n", p->key, p->name, p->group, lo, hi, def);
            }
            return 0;
        } else { usage(); return 2; }
    }
    if (save) {
        char buf[8192]; size_t len = gb_params_save(gb_inst_params(g_inst), buf, sizeof buf);
        FILE *f = fopen(save, "wb");
        if (!f || fwrite(buf, 1, len, f) != len) { fprintf(stderr, "can't write %s\n", save); if (f) fclose(f); return 1; }
        fclose(f);
        fprintf(stderr, "saved %s\n", save);
        if (!render) return 0;
    }
    if (render) return render_wav(render, seconds);

    pthread_t mt;
    bool midi = false;
    if (!no_midi) {
        midi = midi_open();
        if (midi) pthread_create(&mt, NULL, midi_thread, NULL);
        else fprintf(stderr, "WARNING: the ALSA MIDI sequencer couldn't be opened -- running without MIDI input\n");
    }
    int rc = 0;
    if (!strcmp(backend, "pipewire")) {
#if GB_PIPEWIRE
        if (!run_pipewire(argc, argv, device)) {
            if (atomic_load(&g_quit)) rc = 0;
            else { fprintf(stderr, "WARNING: PipeWire unavailable -- falling back to ALSA\n"); rc = run_alsa(NULL); }
        }
#else
        fprintf(stderr, "this build has no PipeWire support -- using ALSA\n");
        rc = run_alsa(device);
#endif
    } else if (!strcmp(backend, "alsa")) {
        rc = run_alsa(device);
    } else { usage(); rc = 2; }
    atomic_store(&g_quit, true);
    if (midi) { pthread_join(mt, NULL); snd_seq_close(g_seq); }
    return rc;
}
