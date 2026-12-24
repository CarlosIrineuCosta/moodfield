import { memo, useContext, useEffect, useState } from 'react';

import { type AudioState, type Bank, type Meters, type MidiState, type PluginState, send } from './bridge';
import { Choice, clock, Hardware, reading } from './controls';
import { findPlugins, kindOf } from './tracks';

export const SoundBrowser = memo(function SoundBrowser({ banks, track, slot, current, ready }: { banks: Bank[]; track: number; slot: number; current: string; ready: boolean }) {
  const [bank, setBank] = useState(0);
  const [search, setSearch] = useState('');
  const words = search.toLowerCase().split(/\s+/).filter(Boolean);
  // A search looks in all banks. The first bank repeats sounds of the others.
  const pool = words.length ? banks.slice(1).flatMap((b) => b.sounds) : banks[Math.min(bank, banks.length - 1)].sounds;
  const matches = pool.filter((s) => words.every((word) => `${s.name} ${s.maker}`.toLowerCase().includes(word)));
  const shown = matches.slice(0, 400);
  const place = shown.findIndex((s) => s.id === current);
  const play = (index: number) => send({ name: 'sound', track, slot, sound: shown[(index + shown.length) % shown.length].id });
  useEffect(() => { document.querySelector('.sound[aria-pressed="true"]')?.scrollIntoView({ block: 'nearest' }); }, [current]);
  return (
    <>
      <div className="banks" role="group" aria-label="Banks">
        {banks.map((b, i) => (
          <button key={b.name} className="bank" aria-pressed={!words.length && i === bank} onClick={() => { setBank(i); setSearch(''); }}>
            {b.name} <span>{b.sounds.length}</span>
          </button>
        ))}
      </div>
      <div className="browse">
        <input id="sound-search" type="search" placeholder="Search all banks" aria-label="Search sounds" value={search} onChange={(e) => setSearch(e.target.value)} />
        <button id="previous-sound" className="plain" disabled={!ready || !shown.length} onClick={() => play(place < 0 ? -1 : place - 1)}>Previous</button>
        <button id="next-sound" className="plain" disabled={!ready || !shown.length} onClick={() => play(place + 1)}>Next</button>
      </div>
      <div className="sound-grid">
        {shown.map((s) => (
          <button key={s.id} className="sound" title={s.maker} disabled={!ready} aria-pressed={current === s.id}
            onClick={() => send({ name: 'sound', track, slot, sound: s.id })}>{s.name}</button>
        ))}
      </div>
      {!shown.length && <p>No sound has this name.</p>}
      {matches.length > shown.length && <p>{matches.length - shown.length} more. Search to find them.</p>}
    </>
  );
});

/** Links each knob and button of a MIDI controller. The bars show what the hand changes. */
export function ControllerPanel({ meters }: { meters?: Meters }) {
  const { state, moved } = useContext(Hardware);
  if (!state) return null;
  const { controls, learning } = state;
  const waiting = controls[learning];
  const groups = [...new Set(controls.map((c) => c.group))];
  const learned = controls.filter((c) => c.control).length;
  const next = controls.reduce((after, c, i) => c.control ? i + 1 : after, 0); // After the last linked control.
  return (
    <section className="controller" aria-label="Controller">
      <div className="row">
        {waiting
          ? <>
              <button id="stop-learn" onClick={() => send({ name: 'stopLearn' })}>Stop</button>
              <button id="skip-learn" onClick={() => send({ name: 'skipLearn' })}>Skip this one</button>
            </>
          : <button id="learn-all" onClick={() => send({ name: 'learn', control: 0, all: true })}>Set up all controls</button>}
        {!waiting && learned > 0 && next < controls.length && <button id="learn-rest" onClick={() => send({ name: 'learn', control: next, all: true })}>Set up the new controls</button>}
        <p id="learn-status" role="status">
          {waiting ? `${waiting.knob ? 'Turn the knob' : 'Press the button'} for ${waiting.group}: ${waiting.label}` : `${learned} of ${controls.length} controls are linked`}
        </p>
      </div>
      <p>Click a control, then touch the knob or button for it. The bar shows its value.</p>
      <div className="control-groups">
        {groups.map((group) => (
          <div key={group} role="group" aria-label={group}>
            <h3>{group}</h3>
            {controls.map((c, i) => {
              if (c.group !== group) return null;
              const now = reading(c.id, meters);
              return (
                <div key={c.id} className="control">
                  <button className="bar link" data-control={c.id} data-live={moved === c.id || undefined} data-waiting={i === learning || undefined} data-linked={!!c.control || undefined}
                    title={c.control || 'Not linked'} onClick={() => send({ name: 'learn', control: i, all: false })}>
                    <i style={{ width: `${(now?.fill ?? 0) * 100}%` }} />
                    <span>{c.label}<small>{/CC \d+/.exec(c.control)?.[0] ?? 'Not linked'}</small></span>
                    <output>{i === learning ? (c.knob ? 'Turn it' : 'Press it') : now?.text}</output>
                  </button>
                  {c.control && <button className="unlink" aria-label={`Unlink ${group} ${c.label}`} onClick={() => send({ name: 'forgetControl', control: i })}>Unlink</button>}
                </div>
              );
            })}
          </div>
        ))}
      </div>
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

/** Everything that a player sets once: the output, the plugins and the tests. */
export const Setup = memo(function Setup({ state, library, midi, playing, source, ready }: { state: AudioState; library?: PluginState; midi?: MidiState; playing: boolean; source?: Meters['source']; ready: boolean }) {
  const [search, setSearch] = useState('');
  const plugins = library?.plugins ?? [];
  const found = findPlugins(plugins, search).slice(0, 200);
  const devices = state.types.flatMap((t) => t.devices.map((d) => ({ value: JSON.stringify([t.name, d]), text: `${t.name}: ${d}` })));
  const reopen = (change: { rate?: number; buffer?: number }) =>
    send({ name: 'open', type: state.type!, device: state.device!, rate: state.rate, buffer: state.buffer, ...change });
  return (
    <>
      <section aria-label="Audio output">
        <h2>Output</h2>
        <div className="settings">
          <Choice id="device" label="Device" value={state.device ? JSON.stringify([state.type, state.device]) : ''} options={devices} disabled={playing}
            onChange={(v) => { const [type, device] = JSON.parse(v); send({ name: 'open', type, device }); }} />
          <Choice id="rate" label="Sample rate" value={String(state.rate ?? '')} disabled={playing || !state.device}
            options={(state.rates ?? []).map((r) => ({ value: String(r), text: `${r} Hz` }))} onChange={(v) => reopen({ rate: Number(v) })} />
          <Choice id="buffer" label="Buffer" value={String(state.buffer ?? '')} disabled={playing || !state.device}
            options={(state.buffers ?? []).map((b) => ({ value: String(b), text: `${b} samples` }))} onChange={(v) => reopen({ buffer: Number(v) })} />
          <button disabled={playing} onClick={() => send({ name: 'rescan' })}>Find devices again</button>
        </div>
        {playing && <p>Stop the sound to change the output.</p>}
        <div className="row">
          {(['tone', 'drone'] as const).map((test) => {
            const active = playing && source === test;
            const label = test === 'tone' ? 'test tone' : 'drone preview';
            return <button key={test} id={test} aria-pressed={active} disabled={!ready || (playing && !active)}
              onClick={() => send(active ? { name: 'stop' } : { name: 'start', source: test })}>{active ? `Stop ${label}` : `Start ${label}`}</button>;
          })}
        </div>
      </section>

      <section aria-label="Plugins">
        <h2>Plugins</h2>
        <div className="row">
          {library?.scanning
            ? <button id="cancel-scan" onClick={() => send({ name: 'cancelScan' })}>Cancel scan</button>
            : <button id="scan" onClick={() => send({ name: 'scanPlugins' })}>Scan for plugins</button>}
          <p id="scan-status" role="status">
            {library?.scanning ? `File ${library.done + 1} of ${library.total}: ${library.current}, ${clock(library.seconds)}` : `${plugins.length} plugins known`}
          </p>
        </div>
        {plugins.length > 0 && <input id="plugin-search" type="search" placeholder="Search by name, maker or type" aria-label="Search all plugins" value={search} onChange={(e) => setSearch(e.target.value)} />}
        <ul className="list known">
          {found.map((p) => <li key={p.id}><span>{p.name}</span><span>{p.maker}</span><span>{kindOf(p)}</span></li>)}
        </ul>
        {(library?.skipped?.length ?? 0) > 0 && (
          <>
            <h3>Skipped files</h3>
            <ul className="list skipped">
              {library!.skipped!.map((p) => (
                <li key={p.file}><span>{p.name}</span><span>{p.reason}</span>
                  <button disabled={library!.scanning} onClick={() => send({ name: 'retryPlugin', file: p.file })}>Try again</button></li>
              ))}
            </ul>
          </>
        )}
      </section>
      <MidiPanel midi={midi} />
    </>
  );
});
