import '@fontsource/montserrat/latin-500.css';
import '@fontsource/roboto/latin-400.css';
import './style.css';

import { useEffect, useRef, useState } from 'react';
import { createRoot } from 'react-dom/client';

import { type AudioState, type Meters, type MidiState, listen, send, type PluginState, type RackState } from './bridge';

const clock = (seconds: number) =>
  `${Math.floor(seconds / 60)}:${String(Math.floor(seconds % 60)).padStart(2, '0')}`;

function Choice(props: {
  label: string;
  value: string;
  options: { value: string; text: string }[];
  disabled?: boolean;
  onChange: (value: string) => void;
}) {
  return (
    <label className="choice">
      <span>{props.label}</span>
      <select value={props.value} disabled={props.disabled} onChange={(e) => props.onChange(e.target.value)}>
        {props.value === '' && <option value="">Choose</option>}
        {props.options.map((o) => <option key={o.value} value={o.value}>{o.text}</option>)}
      </select>
    </label>
  );
}

const noteName = (note: number) => `${['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'][note % 12]}${Math.floor(note / 12) - 1}`;
const isBlack = (note: number) => [1, 3, 6, 8, 10].includes(note % 12);
const pianoNotes = Array.from({ length: 61 }, (_, i) => 24 + i); // C1 to C6

// The PC keyboard as two piano keyboards. The codes name positions, so any language layout works.
const pcKeys = new Map<string, number>();
const addRow = (first: number, codes: string) => codes.split(' ').forEach((code, i) => { if (code !== '-') pcKeys.set(code, first + i); });
addRow(33, 'KeyA'); // A1, below the first C.
addRow(36, 'KeyZ KeyS KeyX KeyD KeyC KeyV KeyG KeyB KeyH KeyN KeyJ KeyM Comma KeyL Period Semicolon Slash');
addRow(48, 'KeyQ Digit2 KeyW Digit3 KeyE KeyR Digit5 KeyT Digit6 KeyY Digit7 KeyU KeyI Digit9 KeyO Digit0 KeyP BracketLeft Equal BracketRight');

function Piano({ meters, instrument }: { meters?: Meters; instrument?: string }) {
  const [hold, setHold] = useState(false);
  const [held, setHeld] = useState<number[]>([]);
  const sounding = meters?.source === 'plugins' && meters.playing ? meters.sounding : [];
  const playing = meters?.playing ?? false;
  useEffect(() => { if (!playing) setHeld([]); }, [playing]);

  const release = (note: number) => { if (!hold) send({ name: 'key', note, down: false }); };
  const press = (note: number) => {
    const down = !(hold && held.includes(note));
    if (hold) setHeld(down ? [...held, note] : held.filter((n) => n !== note));
    send({ name: 'key', note, down });
  };
  // The listeners stay for the whole session, so they read the newest functions from here.
  const [octave, setOctave] = useState(0);
  const live = useRef({ press, release, octave, ready: !!instrument });
  live.current = { press, release, octave, ready: !!instrument };
  useEffect(() => {
    const pressed = new Map<string, number>(); // The note of each key, also after an octave change.
    const onDown = (e: KeyboardEvent) => {
      const typing = e.target instanceof HTMLInputElement && e.target.type === 'search';
      if (typing || e.ctrlKey || e.altKey || e.metaKey) return;
      if (e.code === 'PageUp' || e.code === 'PageDown') {
        e.preventDefault();
        if (!e.repeat) setOctave((o) => Math.max(-1, Math.min(3, o + (e.code === 'PageUp' ? 1 : -1))));
        return;
      }
      const base = pcKeys.get(e.code);
      if (base === undefined) return;
      e.preventDefault();
      if (e.repeat || pressed.has(e.code) || !live.current.ready) return;
      const note = base + 12 * live.current.octave;
      const shared = [...pressed.values()].includes(note); // The two rows overlap.
      pressed.set(e.code, note);
      if (!shared) live.current.press(note);
    };
    const letGo = (code: string) => {
      const note = pressed.get(code);
      pressed.delete(code);
      if (note !== undefined && ![...pressed.values()].includes(note)) live.current.release(note);
    };
    const onUp = (e: KeyboardEvent) => letGo(e.code);
    const onBlur = () => [...pressed.keys()].forEach(letGo); // A lost key-up must not leave a note on.
    window.addEventListener('keydown', onDown);
    window.addEventListener('keyup', onUp);
    window.addEventListener('blur', onBlur);
    return () => {
      window.removeEventListener('keydown', onDown);
      window.removeEventListener('keyup', onUp);
      window.removeEventListener('blur', onBlur);
    };
  }, []);

  const toggleHold = () => {
    held.forEach((note) => send({ name: 'key', note, down: false }));
    setHeld([]);
    setHold(!hold);
  };
  return (
    <div className="piano-area">
      <div className="tools">
        <p id="sounding" role="status">
          {!instrument ? 'Choose a sound first.' : sounding.length ? `${instrument} plays ${sounding.map(noteName).join('  ')}` : `${instrument} is silent. Press a key.`}
        </p>
        <div className="row">
          <button className="plain" disabled={octave <= -1} onClick={() => setOctave(octave - 1)}>Oct down</button>
          <output id="octave">{octave > 0 ? `+${octave}` : octave}</output>
          <button className="plain" disabled={octave >= 3} onClick={() => setOctave(octave + 1)}>Oct up</button>
          <button className="plain" aria-pressed={hold} onClick={toggleHold}>Hold keys</button>
        </div>
      </div>
      <div className="piano" role="group" aria-label="Keyboard">
        {pianoNotes.map((note) => (
          <button key={note} data-note={note} disabled={!instrument} aria-label={noteName(note)}
            className={`${isBlack(note) ? 'black' : 'white'}${sounding.includes(note) ? ' on' : ''}`}
            onPointerDown={(e) => { e.currentTarget.setPointerCapture(e.pointerId); press(note); }}
            onPointerUp={() => release(note)} onPointerCancel={() => release(note)}>
            {note % 12 === 0 ? noteName(note) : ''}
          </button>
        ))}
      </div>
      <p className="keys-hint">{`PC keyboard: Z plays ${noteName(36 + 12 * octave)}, Q plays ${noteName(48 + 12 * octave)}. Page Up and Page Down change the octave. Esc mutes.`}</p>
    </div>
  );
}

function SoundPanel({ rack, meters, ready }: { rack?: RackState; meters?: Meters; ready: boolean }) {
  return (
    <section className="sounds" aria-label="Sounds">
      <h2>Sounds</h2>
      {rack?.sounds.length
        ? <div className="sound-grid">
            {rack.sounds.map((sound) => (
              <button key={sound} className="mood sound" disabled={!ready || !!rack.loading} aria-pressed={rack.sound === sound}
                onClick={() => send({ name: 'sound', sound })}>{sound}</button>
            ))}
          </div>
        : <p>Install Surge XT, then scan for plugins.</p>}
      <Piano meters={meters} instrument={rack?.sound || rack?.instrument} />
      {(['movement', 'brightness', 'space'] as const).map((name) => (
        <label key={name} className="slider">
          <span>{name[0].toUpperCase() + name.slice(1)}</span>
          <input id={name} type="range" min={0} max={1} step={0.01} value={meters?.[name] ?? 0}
            onChange={(e) => send({ name, value: Number(e.target.value) })} />
          <output>{`${Math.round((meters?.[name] ?? 0) * 100)} %`}</output>
        </label>
      ))}
    </section>
  );
}

function RackPanel({ rack }: { rack?: RackState }) {
  return (
    <section className="plugins" aria-label="Layer 1">
      <h2>Layer 1</h2>
      <ul className="list rack">
        {(['instrument', 'effect'] as const).map((kind, slot) => (
          <li key={kind}>
            <span>{kind === 'instrument' ? 'Instrument' : 'Effect'}</span>
            <strong id={`slot-${kind}`}>{rack?.[kind] || 'Empty'}</strong>
            <button className="plain" disabled={!rack?.[kind]} onClick={() => send({ name: 'openPlugin', slot })}>Open window</button>
            <button className="plain" disabled={!rack?.[kind]} onClick={() => send({ name: 'removePlugin', slot })}>Remove</button>
          </li>
        ))}
      </ul>
      {rack?.loading && <p role="status">Loading {rack.loading}</p>}
      {rack?.error && <p className="error" role="alert">{rack.error}</p>}
    </section>
  );
}

function PluginPanel({ library }: { library?: PluginState }) {
  const [search, setSearch] = useState('');
  const plugins = library?.plugins ?? [];
  const words = search.toLowerCase().split(/\s+/).filter(Boolean);
  const matches = plugins.filter((p) => words.every((word) => `${p.name} ${p.maker}`.toLowerCase().includes(word)));
  const shown = matches.slice(0, 60);
  return (
    <section className="plugins" aria-label="Plugins">
      <h2>Plugins</h2>
      <div className="tools">
        {library?.scanning
          ? <button id="cancel-scan" className="plain" onClick={() => send({ name: 'cancelScan' })}>Cancel scan</button>
          : <button id="scan" className="plain" onClick={() => send({ name: 'scanPlugins' })}>Scan for plugins</button>}
        <p id="scan-status" role="status">
          {library?.scanning
            ? `File ${library.done + 1} of ${library.total}: ${library.current}, ${clock(library.seconds)}`
            : `${plugins.length} plugins known`}
        </p>
      </div>
      {plugins.length > 0 && (
        <input id="plugin-search" type="search" placeholder="Search by name or maker" aria-label="Search plugins"
          value={search} onChange={(e) => setSearch(e.target.value)} />
      )}
      <ul className="list">
        {shown.map((p) => (
          <li key={p.id}><span>{p.name}</span><span>{p.maker}</span><span>{p.instrument ? 'Instrument' : 'Effect'}</span>
            <button className="plain load" aria-label={`Load ${p.name}`} onClick={() => send({ name: 'loadPlugin', id: p.id })}>Load</button></li>
        ))}
      </ul>
      {matches.length > shown.length && <p>{matches.length - shown.length} more. Search to find them.</p>}
      {(library?.skipped?.length ?? 0) > 0 && (
        <>
          <h3>Skipped files</h3>
          <ul className="list skipped">
            {library!.skipped!.map((p) => (
              <li key={p.file}><span>{p.name}</span><span>{p.reason}</span>
                <button className="plain" disabled={library!.scanning} onClick={() => send({ name: 'retryPlugin', file: p.file })}>Try again</button></li>
            ))}
          </ul>
        </>
      )}
    </section>
  );
}

function MidiPanel({ midi }: { midi?: MidiState }) {
  return (
    <section className="midi" aria-label="MIDI input">
      <h2>MIDI input</h2>
      <ul className="ports">
        {midi?.ports.map((port) => (
          <li key={port.name}>
            {/* A new key restarts the flash for each message. */}
            <span key={port.count} className={port.count > 0 ? 'lamp flash' : 'lamp'} aria-hidden="true" />
            {port.name}
            <span className="count">{port.open ? `${port.count} messages` : 'Not open'}</span>
          </li>
        ))}
        {midi?.ports.length === 0 && <li>No MIDI input found.</li>}
      </ul>
      <ol className="messages">
        {midi?.recent.map((message, i) => (
          <li key={i}><span>{message.text}</span><span>{message.port}</span><code>{message.raw}</code></li>
        ))}
        {midi?.recent.length === 0 && <li>No message yet. Turn a knob.</li>}
      </ol>
    </section>
  );
}

function SafetyBar({ meters }: { meters?: Meters }) {
  const muted = meters?.muted ?? false;
  const [dragged, setDragged] = useState<number>();
  const volume = dragged ?? meters?.volumeDb ?? -60;

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => { if (e.key === 'Escape') send({ name: 'mute', value: true }); };
    window.addEventListener('keydown', onKey, true);
    return () => window.removeEventListener('keydown', onKey, true);
  }, []);

  return (
    <section className="safety" aria-label="Safety">
      <button id="mute" className={muted ? 'mute active' : 'mute'} aria-pressed={muted}
        onClick={() => send({ name: 'mute', value: !muted })}>
        {muted ? 'Muted. Unmute' : 'Mute'}
      </button>
      <label className="slider">
        <span>Master volume</span>
        <input id="volume" type="range" min={-60} max={0} step={1} value={volume}
          onChange={(e) => { const db = Number(e.target.value); setDragged(db); send({ name: 'volume', db }); }}
          onPointerUp={() => setDragged(undefined)} onBlur={() => setDragged(undefined)} />
        <output>{volume <= -60 ? 'Silent' : `${volume} dB`}</output>
      </label>
      <button id="panic" className="plain" onClick={() => send({ name: 'panic' })}>Panic</button>
    </section>
  );
}

const moods = ['Luminous', 'Open', 'Suspended', 'Shadow', 'Veiled'];

function App() {
  const [state, setState] = useState<AudioState>();
  const [meters, setMeters] = useState<Meters>();
  const [midi, setMidi] = useState<MidiState>();
  const [rack, setRack] = useState<RackState>();
  const [library, setLibrary] = useState<PluginState>();

  useEffect(() => {
    const removers = [listen<AudioState>('state', setState), listen<Meters>('meters', setMeters), listen<MidiState>('midi', setMidi), listen<RackState>('rack', setRack),
      listen<PluginState>('plugins', (news) => setLibrary((old) => ({ ...old, ...news })))];
    send({ name: 'state' });
    return () => removers.forEach((remove) => remove());
  }, []);

  if (!state) return <main><p>Connecting to the audio engine.</p></main>;

  const playing = meters?.playing ?? false;
  const ready = meters?.running ?? false;
  const hint = !ready ? 'Choose an output first.'
    : meters?.muted ? 'The output is muted. The sound keeps running.'
    : meters?.notes === 'one' && meters.source === 'plugins' ? 'The plugin holds one low D. Its own sequencer can play on top.'
    : meters?.notes === 'keys' && meters.source === 'plugins' ? 'Only your keys play. Press Chord to add the chords.'
    : meters?.source === 'plugins' ? 'The chord changes by itself. Speed sets how often. Your keys play on top.'
    : 'The drone is louder than the tone. Moods change one voice at a time.';
  const devices = state.types.flatMap((t) =>
    t.devices.map((d) => ({ value: JSON.stringify([t.name, d]), text: `${t.name}: ${d}` })));
  const current = state.device ? JSON.stringify([state.type, state.device]) : '';
  const reopen = (change: { rate?: number; buffer?: number }) =>
    send({ name: 'open', type: state.type!, device: state.device!, rate: state.rate, buffer: state.buffer, ...change });
  const glow = playing ? Math.max(0, Math.min(1, ((meters?.peakDb ?? -100) + 60) / 40)) : 0;

  return (
    <main>
      <SafetyBar meters={meters} />
      <header>
        <h1>Moodfield</h1>
        {state.testMode && <p className="notice">Test mode. No sound reaches the output.</p>}
      </header>

      <section className="settings" aria-label="Audio device">
        <Choice label="Output" value={current} options={devices} disabled={playing}
          onChange={(v) => { const [type, device] = JSON.parse(v); send({ name: 'open', type, device }); }} />
        <Choice label="Sample rate" value={String(state.rate ?? '')} disabled={playing || !state.device}
          options={(state.rates ?? []).map((r) => ({ value: String(r), text: `${r} Hz` }))}
          onChange={(v) => reopen({ rate: Number(v) })} />
        <Choice label="Buffer" value={String(state.buffer ?? '')} disabled={playing || !state.device}
          options={(state.buffers ?? []).map((b) => ({ value: String(b), text: `${b} samples` }))}
          onChange={(v) => reopen({ buffer: Number(v) })} />
        <button className="plain" disabled={playing} onClick={() => send({ name: 'rescan' })}>Find devices again</button>
      </section>

      {state.error && <p className="error" role="alert">{state.error}</p>}

      <section className="tone">
        <div className="light" style={{ opacity: 0.12 + glow * 0.88 }} aria-hidden="true" />
        <div className="row">
          {(['plugins', 'drone', 'tone'] as const).map((source) => {
            const active = playing && meters?.source === source;
            const label = { plugins: 'plugins', drone: 'drone preview', tone: 'test tone' }[source];
            return (
              <button key={source} id={source} className={active ? 'main active' : 'main'} disabled={!ready || (playing && !active) || (source === 'plugins' && !rack?.instrument)}
                onClick={() => send(active ? { name: 'stop' } : { name: 'start', source })}>
                {active ? `Stop ${label}` : `Start ${label}`}
              </button>
            );
          })}
        </div>
        <div className="row" role="group" aria-label="Mood">
          {moods.map((mood, index) => (
            <button key={mood} className="mood" disabled={!ready} aria-pressed={meters?.mood === index}
              onClick={() => send({ name: 'mood', index })}>{mood}</button>
          ))}
        </div>
        <div className="row" role="group" aria-label="Notes for the plugins">
          {([['Chord', 'chord'], ['One note', 'one'], ['Only my keys', 'keys']] as const).map(([label, value]) => (
            <button key={label} className="mood" disabled={!rack?.instrument} aria-pressed={meters?.notes === value}
              onClick={() => send({ name: 'notes', value })}>{label}</button>
          ))}
          <button id="next-chord" className="plain" disabled={!playing || meters?.source !== 'plugins' || meters.notes !== 'chord'}
            onClick={() => send({ name: 'nextChord' })}>Next chord</button>
        </div>
        <label className="slider">
          <span>Speed</span>
          <input id="speed" type="range" min={-2} max={3} step={0.25} value={Math.log2(meters?.speed ?? 1)}
            onChange={(e) => send({ name: 'speed', value: 2 ** Number(e.target.value) })} />
          <output>{`${Number((meters?.speed ?? 1).toFixed(2))}x`}</output>
        </label>
        <p>{hint}</p>
      </section>

      <SoundPanel rack={rack} meters={meters} ready={ready} />

      <RackPanel rack={rack} />

      <PluginPanel library={library} />

      <MidiPanel midi={midi} />

      <dl className="readout">
        <div><dt>Time</dt><dd>{clock(meters?.seconds ?? 0)}</dd></div>
        <div><dt>Peak</dt><dd>{(meters?.peakDb ?? -100) <= -100 ? 'Silent' : `${meters!.peakDb.toFixed(1)} dBFS`}</dd></div>
        <div><dt>Audio load</dt><dd>{(meters?.load ?? 0).toFixed(1)} %</dd></div>
        <div><dt>Dropouts</dt><dd id="dropouts">{meters?.dropouts ?? 0}</dd></div>
      </dl>
    </main>
  );
}

createRoot(document.getElementById('root')!).render(<App />);
