# AMY slimdown: sequencer, transfer and AMYboard codes move out

Status: design spike, revision 3 (after Brian's and Dan's answers). Nothing is implemented.

## Goal

AMY does synthesis, analysis, effects, MIDI and CV. It also keeps one small
piece of timing: play this event at a given time. Everything else listed here
leaves AMY, and Tulip, AMYboard and tulip2 keep what they can do today.

| Leaves AMY | Goes to |
| --- | --- |
| Repeating patterns, tags, tick clock, transport, MIDI clock sync (`H`, `zY`, `zC`, `RESET_SEQUENCER`) | A sequencer in each host: one in tulipcc, a new one in tulip2 |
| File transfer (`zT`, `zD`) | tulipcc, in C |
| Sample transfer over the wire (`z<n>` + base64 chunks, `transfer.c`) | Removed. Hosts load samples with a C call |
| AMYboard control (`zB` reboot, `zI` ping, `zP` exec, sysex ring and acks) | tulipcc, in C |
| MicroPython calls inside `amy_midi.c` and `parse.c` | tulipcc |

Stays in AMY: scheduled one-off events (new, below), `tempo` and PCM `fit`,
disk samples (`zF`), bus sampling (`zS`/`zO`), the wavetable ladder (`zW`),
the file I/O hooks, MIDI and CV.

## 1. Scheduling that stays in AMY

AMY plays a message at a time you name. One-off only: no repeat, no tags.

| Python | Wire | Meaning |
| --- | --- | --- |
| `time=ms` | `t` | Absolute, on the `amy_sysclock()` millisecond clock |
| `time_delta=ms` | `q` | Relative to when AMY receives the message |

Both letters are free today (`t` was the old `time=`; `q` was never used). Two
codes mean no negative numbers and no sentinel values. `delay` was avoided as a
name because AMY has a delay effect.

```python
amy.send(synth=1, note=60, vel=1)
amy.send(synth=1, note=60, vel=0, time_delta=300)      # note-off, sent with the note-on
amy.send(synth=1, note=64, vel=1, time=amy.ticks_ms() + 1000)
```

How it works:

- Nothing is parsed until it is due. A scheduled message is parked as its
  wire string, so voice allocation, patch loads and resets all happen at play
  time, not at send time.
- That holds for the C API too: `amy_add_event()` with a future `time` or
  `time_delta` rewrites the event as its wire string and parks it.
- History: until 2026-07-28 `time=` was parsed and converted to deltas at
  send. Parking the string dates from 71e3e506, three days before `time=`
  was removed.
- The store is sorted by time and bounded (`AMY_MAX_SCHEDULED`, 4096). It
  suits PR #1318: senders push to the ring, the render thread owns the store.
- `t` and `q` schedule only as the first command of a message, like `H`.
- Two existing tests changed with this: a MIDI note output's note and a
  `RESET_ALL_OSCS`, each sent with a future time, used to act partly at send
  and now act wholly when due.
- `time_delta` is measured from the block in which AMY receives the message. A
  note-on and its delayed note-off sent together are exactly `time_delta` apart.
- `time_delta` inside a message that a host sequencer fires is measured from the
  firing. This is the cure for stuck notes in Dan's notes on #1151: the
  sequencer fires the note-on and a delayed note-off together, and clearing
  the pattern afterwards cannot remove the note-off, because AMY holds it.
- `reset=RESET_EVENTS` clears what is pending. `RESET_TIMEBASE` re-times it.
- A `time` already past plays now.

What from #1151 and #1158 lands in AMY: relative time and "schedule the
note-off with the note-on". The rest (sequence groups, start/stop, alignment
periods, mute) is sequencer work and belongs to the hosts.

## 2. Tempo and fit

`fit` stays in ticks (48 per quarter note) and `tempo` stays in AMY. The tick
counter goes; AMY only needs the length of a tick.

Tempo becomes settable per player, so samples can run at different tempos at
once:

```python
amy.send(tempo=120)                                # global default, as today
amy.send(bus=1, tempo=87)                          # fit players on bus 1
amy.send(synth=3, tempo=87)                        # this synth's fit players
amy.send(synth=3, note=60, vel=1, fit=192)         # 4 beats at 87 bpm
amy.send(synth=4, note=60, vel=1, fit=192, tempo=140)   # per event
```

- A fit player uses its own tempo if one is set, else its bus's tempo if one
  is set, else the global one.
- `pcm.c` already rescales a sounding note when the tempo changes
  (`us_per_tick_ref`). That check moves from the global value to the osc's
  effective value. Nothing else in the fit engine changes.
- The bus tier is for tulip2: its sequencers are per bus, so one message
  retimes every fit player on that bus.

## 3. Hooks AMY gains

All optional; unset means today's behaviour minus the removed features.

```c
// Top of amy_add_message. Return true to consume the message.
// Hosts use it for 'H...' and for transfer payload chunks.
bool (*amy_external_message_hook)(char *message, bool from_sysex);

// Every 'z' sub-command, before AMY looks at it. Returns chars consumed,
// 0 = not mine. First look, so a host can take zY over before AMY drops it.
uint16_t (*amy_external_wire_command_hook)(char *arg);

// Top of amy_execute_deltas, on the render thread, before due events play.
// May add events. This is where a host sequencer ticks.
void (*amy_external_block_start_hook)(void);

// A sysex with the SPSS id (00 03 45). Return true to consume;
// false lets AMY parse the payload as a wire message.
bool (*amy_external_sysex_hook)(uint8_t *payload, uint16_t len, uint8_t port);

// MIDI realtime bytes (F8 FA FB FC), for a host sequencer's clock sync.
void (*amy_external_midi_realtime_hook)(uint8_t byte, uint8_t port);

// After a reset with RESET_* flags has played, on the render thread, no lock
// held. How a host sequencer hears RESET_SEQUENCER, including the one the
// overload failsafe sends.
void (*amy_external_reset_hook)(uint32_t flags);
```

Removed: `amy_external_sequencer_hook`, `amy_external_exec_hook`,
`amy_external_reboot_hook`, `amy_external_file_transfer_done_hook`, and the
web `amy_sequencer_js_hook`.

The Python `amy.send()` map drops `ticks`, `sequencer_run`,
`external_midi_sync`, `load_sample` and `transfer_file`. Hosts that keep those
wire codes add them back with a small registration call
(`amy.add_wire_codes({...})`), so `amy.send(ticks=...)` still works on Tulip.

## 4. tulipcc sequencer (Tulip and AMYboard)

`tulip/shared/sequencer.c`: today's AMY `sequencer.c` moved over, joined with
`tsequencer.c`. Same behaviour, same wire format.

- Ticks from the block-start hook, on the sample clock, as now.
- Claims `H tick,period,tag` through the message hook, so every sender keeps
  working: `amy.send(ticks=...)`, `AMYSequence`, the web editor over sysex.
- Claims `zY`, `zC` and `RESET_SEQUENCER`. Reads MIDI clock from the realtime
  hook and sends clock out through AMY's MIDI out.
- Fires stored wire strings with `amy_add_message()`.
- Calls the Python tick callbacks directly; the trip through
  `amy_external_sequencer_hook` goes away.
- Forwards tempo to AMY, so `fit` follows it.
- The existing sequencer C tests move with it.

**Web.** Tulip web, AMYboard web and the tutorial REPL run AMY as a separate
wasm in an AudioWorklet and use its sequencer today. Decided:
tulipcc builds its own audio wasm from AMY's sources plus
  its `sequencer.c`, so timing is the same as native. AMY's web Makefile needs a
way to take extra sources.

## 5. tulip2 sequencer

New code in tulip2, not shared with tulipcc. One sequencer per bus, each with
its own tempo, transport and tick count, so several tempos run at once.

- Ticks from the same block-start hook. tulip2 links AMY in on every target,
  web included, so there is no split-wasm problem.
- C API first (`seq_add(bus, tick, period, tag, wire)`, `seq_tempo(bus, bpm)`,
  `seq_start/stop/clear`), bound to MicroPython. `synth.py`'s `Seq` and
  `Ticks` move onto it; the `H` wire code can stay as a thin compatibility
  layer through the message hook.
- Each sequencer sets the tempo for fit players on its bus (section 2).
- MIDI clock out: the last sequencer that turned it on owns it.
- This is the place for the ideas in #1158: groups, aligned start and stop,
  mute.

## 6. tulipcc: AMYboard link and file transfer

`tulip/shared/amyboard_link.c` owns everything AMYboard-specific, fed by the
sysex hook: the sysex ring and `AK` acks, `zB` reboot, `zI` ping, `zP` exec,
`zT` file transfer, `zD` dump, `zA`. The bytes on the wire do not change, so
the web editor, `amyboardctl`, HWCI and the load sweep need no edits. It
pauses the sequencer around a transfer itself.

## 7. Samples without wire transfer

Two C calls, bound for CPython, MicroPython and the web through the C API
generator:

```c
int32_t amy_pcm_alloc(preset, frames, samplerate, channels, midinote, loopstart, loopend);
int32_t amy_pcm_write(data, n_bytes, preset, offset_frames);
```

`amy.load_sample()` and `amy.load_sample_bytes()` use them where the platform
has the C API, a buffer of 2048 frames at a time, and fall back to the wire
where it does not. The fallback goes when the wire transfer does.

| Host | How it gets them |
| --- | --- |
| CPython `amy` module | Built in (`c_amy.pcm_alloc`, `c_amy.pcm_write`) |
| Tulip, AMYboard (native) | `tulip.amy_pcm_alloc` / `amy_pcm_write`, through the generated MicroPython table, on the next amy bump |
| Web (tulipcc) | `amy_c_api.pcm_alloc` / `pcm_write` in the generated JS; the main thread copies the bytes into the wasm heap |
| tulip2 | Has its own (`pcm_mem.h`); can move to these or keep it |

## 8. Other call sites in this repo

- **gamma9001**: ships its own small JS step sequencer that schedules with
  `time=`. This is roughly what it did before #1161.
- **tutorial.html**: examples that use `ticks=` change to `time=`/`time_delta=`, or
  run on the tulipcc web build.
- **BillieJeanScheduled**, `amy/test.py`: rewritten on `time=`.
- **Godot, JS API**: regenerated maps lose the sequencer codes, gain `time`
  and `time_delta`.
- **Sequencer C tests**: move to tulipcc with the code. New tests for the
  scheduler here.

## What plain AMY users lose

Arduino, pip, Godot and bare C users keep `time=` and `time_delta=`. They lose
repeating patterns, tags, transport, MIDI clock sync, and sending samples or
files over the wire. Anyone driving AMY's sequencer over the wire from another
process (the author of #1151 does) has to keep the pattern on their side and
send timed events.

## Status

**Step 1, AMY additive: done** on branch `slimdown-additive`, with tests:
the `t`/`q` scheduler and `time=`/`time_delta=`, tempo per osc and per bus,
the six hooks, and the sample-load calls. Built and tested on a Mac; the web
target builds; not run on hardware or in a browser.

**Step 2, tulip2: desktop done** on tulip2 branch `per-bus-sequencer` (local,
not pushed), with its amy pin on `slimdown-additive`. `drivers/bus_seq.c` is
one sequencer per bus on the hooks; it claims `H`, `zY`, `RESET_SEQUENCER`
and follows `RESET_TIMEBASE` and the global `tempo`, so no app changed. A
fourth `ticks=` value names the bus. The device and web drivers have the same
change but were not built. `Seq` and `Group` in `synth.py` do not use the
per-bus calls yet, and MIDI clock out still comes from AMY's sequencer.

**Step 3, tulipcc: mostly done** on tulipcc branch `amy-slimdown` (local, not
pushed), with its amy pin on `slimdown-additive`.

- `tulip/shared/tsequencer.c` is the sequencer (kept under that name: AMY's
  `sequencer.h` is still on the include path). It is AMY's event store, tick
  clock, transport and MIDI clock sync, moved onto the hooks, beside the
  Python tick callbacks that were already there. It claims `H`, `zY`, `zC` and
  `RESET_SEQUENCER`, follows `RESET_TIMEBASE` and the global `tempo`, and
  mirrors its count into `amy_global.sequencer_tick_count`, so
  `amy.sequencer_ticks()` still reads right until the removal.
- `tulip/shared/amyboard_link.c` is the editor's link: `zT`, `zD`, `zP`, `zB`,
  `zI`, the transfer chunks, the sysex ring and the `AK` acks. Same bytes on
  the wire.
- Web: `tulip/shared/build_audio_wasm.sh` builds AMY's `make web` with the
  sequencer compiled in (`WEB_EXTRA_SOURCES`, `AMY_WEB_CONFIG_HOOK`,
  `AMY_WEB_MAIN_LOOP_HOOK`, added to AMY for this).

Tested in the host build of the AMYboard firmware
(`tulip/vcvrack/test/run_host_tests.sh`: sequencer, link, and the two tests
that were there) and in a browser on the AMYboard simulator. The Mac desktop
app builds. Not built: the ESP32 targets and Tulip's own web app. Not run on
hardware, so the sysex ring, which exists only on the boards, is untested.

The two things left in step 3 were done with step 5 (below).

**Step 4, this repo's own call sites: done** on `slimdown-additive`. Nothing
here uses AMY's sequencer any more except its own tests, which go with it.

- gamma9001 schedules each step with `time=` in milliseconds and no longer
  sets AMY's tempo; Stop drops what is pending with `RESET_EVENTS`.
- The tutorial and the JS REPL example use `time_delta=`/`time=`. The tutorial's
  MicroPython (`docs/micropython.*`) was rebuilt from tulipcc so its frozen
  `amy` knows `time_delta`, and `amyrepl.js` gives it `amy.ticks_ms()`.
- `BillieJeanScheduled` and `AMY_dynamics` schedule their own bars from
  `loop()`; `AMY_MIDI_Synth`, `amy/examples.py`, `amy/xanadu.py` and the C
  drum examples (now `example_scheduled_drums*`) write the pattern out with
  times.
- `amy/test.py` gains `TestScheduledTime`, `TestScheduledTimeDelta` and
  `TestScheduledSynthDrums`. The three sequencer tests stay until step 5.

Checked: the Python and C tests, the four sketches compile for a Pico 2, and
gamma9001 and the tutorial run in a browser against this branch's web build.
Nothing was listened to, and no sketch ran on a board.

**Step 5, the removal: done** on branch `slimdown-removal` (local, on top of
`slimdown-additive`), with tulipcc and tulip2 moved onto it on their own
branches (local).

Gone from AMY: `sequencer.c`, `H` and `ticks`, the tags and transport (`zY`),
MIDI clock sync (`zC`, and the clock in and out in `amy_midi.c`), samples and
files over the wire (`z<preset>,<frames>`, `zT`, `zD`, the base64 code),
`zP`, `zB`, `zI`, the sysex copy ring, and the hooks and config that served
them (`amy_external_sequencer_hook`, `amy_external_midi_sync`,
`amy_external_file_transfer_done_hook`, `amy_external_exec_hook`,
`amy_external_reboot_hook`, `max_sequencer_tags`).

Kept: the `t`/`q` scheduler, tempo (global, per bus, per osc) for `fit`,
`AMY_SEQUENCER_PPQ` as the length of a tick, `zF` (now read straight from the
file hooks), `zS`/`zO`, `zW`, `z<preset>,0` to unload, the state dump as a C
call, and the six host hooks. `RESET_SEQUENCER` still exists and only reaches
the reset hook. A leading `H` with no host to take it is dropped with one
warning.

New: `amy.add_wire_codes()`, so a host teaches `amy.send()` its own keywords
(`ticks`, `sequencer_run`, ...). tulipcc and tulip2 call it as they load, and
each carries the same codes in its generated C keyword map.

What the hosts took over at this step:

- tulipcc: its own tag count and sync modes; `zF`, which it loads on the
  MicroPython thread because the file system is MicroPython's;
  `amy.sequencer_ticks()` and `amy.transfer_file()`, kept working from
  `tulip.py`. `test_amy_sequencer.py` now checks `sequencer.py` against a
  model of the event store.
- tulip2: `amy.load_sample()` through AMY's C calls, bound as
  `c_amy.amy_pcm_alloc` / `amy_pcm_write` (its own `pcm_alloc` / `pcm_write`
  take other arguments).

Checked on a Mac: AMY's C and Python tests (143, four sequencer and transfer
tests removed), `make check-c-api`, the web build, and three sketches compile
for a Pico 2. tulipcc: the host firmware tests, with new checks for
`disk_sample` and `transfer_file`; the Mac desktop app, the AMYboard web app
and Tulip's web app build; the AMYboard simulator runs in a browser (ticks,
a repeating pattern, a `time_delta` note). tulip2: `tests/test_bus_seq`, the
Mac desktop build with `tools/test_bus_seq.py`, and `amy.load_sample()`
there. gamma9001 and the tutorial run in a browser against this branch's web
build, with `docs/micropython.wasm` rebuilt.

On hardware: tulipcc's PR firmware (shorepine/tulipcc#1478, built by its CI)
runs on an AMYboard and on a Tulip CC, tried by Brian. tulip2's build runs on
its board: the sequencer ticks, a tagged event stores and clears, and
`amy.load_sample_bytes()` loads, checked over the console.

Not checked: AMY alone on hardware (an Arduino sketch on a board); Godot,
Windows and Daisy builds of AMY, whose source lists were edited by hand, so
this PR's CI is their first build; Tulip's web app in a browser.

Still open:

- `experiments/sampler/` (`play_sampler.py`, `play_cleanbreaks.py`) still
  schedules with `ticks=` and will not run until it is moved to `time=`.
- tulipcc's `tulip/server/refdocs/amy/` is a vendored copy of AMY's docs and
  still describes the sequencer; it refreshes from AMY's `main`.
- The version: this is a breaking change (see `docs/upgrading.md`, written
  for 1.3.0), and the release workflow only bumps the patch number.
- Order of merging: AMY first; tulipcc and tulip2 then pin the release. The
  automatic tulipcc pin PR that follows an AMY merge will not build until the
  tulipcc branch is in.


## Order of work

1. AMY, additive: `time=`/`time_delta=` scheduler, per-player tempo, the five
   hooks, the sample-load bindings. Nothing removed. One or two PRs.
2. tulip2: new per-bus sequencer on the hooks.
3. tulipcc: `tsequencer.c`, `amyboard_link.c`, sample loading, web audio build.
4. gamma9001, tutorial, examples, tests in this repo.
5. AMY removal: `sequencer.c`, `transfer.c`, the `z` codes, the MicroPython
   calls. Release as 1.3.0.

## Open questions

None. Wire letters `t` and `q` stand unless someone objects.
