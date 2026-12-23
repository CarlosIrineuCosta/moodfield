import '@fontsource/montserrat/latin-500.css';
import '@fontsource/roboto/latin-400.css';
import './style.css';

import { useEffect, useState } from 'react';
import { createRoot } from 'react-dom/client';

import { type AudioState, type Meters, type MidiState, listen, send } from './bridge';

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

function App() {
  const [state, setState] = useState<AudioState>();
  const [meters, setMeters] = useState<Meters>();
  const [midi, setMidi] = useState<MidiState>();

  useEffect(() => {
    const removers = [listen<AudioState>('state', setState), listen<Meters>('meters', setMeters), listen<MidiState>('midi', setMidi)];
    send({ name: 'state' });
    return () => removers.forEach((remove) => remove());
  }, []);

  if (!state) return <main><p>Connecting to the audio engine.</p></main>;

  const playing = meters?.playing ?? false;
  const ready = meters?.running ?? false;
  const devices = state.types.flatMap((t) =>
    t.devices.map((d) => ({ value: JSON.stringify([t.name, d]), text: `${t.name}: ${d}` })));
  const current = state.device ? JSON.stringify([state.type, state.device]) : '';
  const reopen = (change: { rate?: number; buffer?: number }) =>
    send({ name: 'open', type: state.type!, device: state.device!, rate: state.rate, buffer: state.buffer, ...change });
  const glow = playing ? Math.max(0, Math.min(1, ((meters?.peakDb ?? -100) + 60) / 40)) : 0;

  return (
    <main>
      <header>
        <h1>Moodfield</h1>
        {state.muted && <p className="notice">Muted test mode. No sound reaches the output.</p>}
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
        <button id="tone" className="main" disabled={!ready} onClick={() => send({ name: playing ? 'stop' : 'start' })}>
          {playing ? 'Stop test tone' : 'Start test tone'}
        </button>
        <p>{ready ? 'A quiet 220 Hz tone at -36 dBFS.' : 'Choose an output first.'}</p>
      </section>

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
