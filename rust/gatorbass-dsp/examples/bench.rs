//! Performance gauge: renders typical and worst-case loads and reports how fast the DSP runs
//! against real time. `make bench`, or `cargo run --release --example bench` (always --release:
//! debug builds are many times slower and say nothing about the plugin).
//!
//! For each case: x real time (how many seconds of audio one second of one CPU core renders) and
//! the share of one core it needs to play live. Also the worst single block against its deadline:
//! an average can look fine while one expensive block (a note-on, a redesign) causes a dropout.
use gatorbass_dsp::{params::*, string::EXC_BOW, Instrument};
use std::time::Instant;

const BLOCK: usize = 256;

struct Case { name: &'static str, setup: fn(&mut Instrument), notes: &'static [i32] }

fn run(case: &Case, sr: f32, seconds: f32) -> (f64, f64) {
    let mut inst = Instrument::new(sr);
    (case.setup)(&mut inst);
    let n = (seconds * sr) as usize;
    let (mut l, mut r) = (vec![0.0f32; BLOCK], vec![0.0f32; BLOCK]);
    let retrigger = (0.5 * sr) as usize; // a new strike every half second: note-ons are costly
    let mut worst = 0.0f64;
    let start = Instant::now();
    let mut pos = 0;
    while pos < n {
        let t0 = Instant::now();
        if pos % retrigger < BLOCK {
            for &k in case.notes { inst.note_on(k, 100); }
        }
        l.fill(0.0); r.fill(0.0);
        inst.process(&mut l, &mut r);
        std::hint::black_box((&l, &r));
        worst = worst.max(t0.elapsed().as_secs_f64());
        pos += BLOCK;
    }
    let total = start.elapsed().as_secs_f64();
    let block_deadline = BLOCK as f64 / sr as f64;
    (seconds as f64 / total, worst / block_deadline)
}

fn main() {
    let cases = [
        Case { name: "1 note, defaults (Mono)", setup: |_| {}, notes: &[33] },
        Case { name: "4-note chord, Poly", setup: |i| { i.p.set_key("play_mode", PLAY_POLY as f32); }, notes: &[28, 35, 40, 43] },
        Case { name: "6 strings, Poly, Bass 6, everything on", setup: |i| {
            for (k, v) in [("play_mode", 0.0), ("string_set", 2.0), ("body", 60.0), ("pol_width", 50.0), ("buzz", 30.0),
                           ("preamp", 1.0), ("vib_amount", 50.0), ("sympathetic", 100.0)] { i.p.set_key(k, v); }
        }, notes: &[23, 30, 35, 40, 45, 50] },
        Case { name: "1 note, bowed", setup: |i| { i.p.set_key("exciter", EXC_BOW as f32); }, notes: &[33] },
    ];
    println!("GatorBass DSP benchmark ({}-sample blocks; release build)", BLOCK);
    println!("{:<42} {:>8} {:>12} {:>10} {:>18}", "case", "rate", "x real time", "% of core", "worst block/deadline");
    for sr in [48000.0f32, 96000.0] {
        for c in &cases {
            let (rt, worst) = run(c, sr, 10.0);
            println!("{:<42} {:>6}k {:>12.1} {:>9.2}% {:>17.1}%", c.name, sr / 1000.0, rt, 100.0 / rt, 100.0 * worst);
        }
    }
}
