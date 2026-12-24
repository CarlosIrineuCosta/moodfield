import '@fontsource/montserrat/latin-500.css';
import '@fontsource/roboto/latin-400.css';
import './theme.css';
import './style.css';

import { Tabs } from 'radix-ui';
import { useEffect, useMemo, useState } from 'react';
import { createRoot } from 'react-dom/client';

import { type AudioState, type Bank, type ControlState, type Costs, listen, type Meters, type MidiState, type PluginState, type RackState, send } from './bridge';
import { AllTracks, Bar, Choice, clock, Hardware, LedMeter, moods, reading, speedText, Switcher } from './controls';
import { ControllerPanel, Setup, SoundBrowser } from './panels';
import { Piano } from './piano';
import { SchemeSwitch } from './schemes';
import { DevCosts, MasterInserts, memoryText, soundsOf, Tracks } from './tracks';

/** Always visible: what makes the sound safe, and the controls for the whole piece. */
function TopBar({ meters, ready, hasInstrument, last }: { meters?: Meters; ready: boolean; hasInstrument: boolean; last?: { group: string; label: string; id: string } }) {
  const muted = meters?.muted ?? false;
  const playing = meters?.playing ?? false;
  const active = playing && meters?.source === 'plugins' && !meters.onlyKeys;
  const blocked = playing && !active && meters?.source !== 'plugins';
  const now = last && reading(last.id, meters);

  useEffect(() => {
    // Esc closes an open menu first. Without a menu it always mutes.
    const onKey = (e: KeyboardEvent) => { if (e.key === 'Escape' && !document.querySelector('.menu')) send({ name: 'mute', value: true }); };
    window.addEventListener('keydown', onKey, true);
    return () => window.removeEventListener('keydown', onKey, true);
  }, []);

  return (
    <header className="top" aria-label="Main controls">
      <div className="top-row">
        <button id="mute" className={muted ? 'active' : ''} aria-pressed={muted} onClick={() => send({ name: 'mute', value: !muted })}>{muted ? 'Muted. Unmute' : 'Mute'}</button>
        <button id="panic" onClick={() => send({ name: 'panic' })}>Panic</button>
        <button id="plugins" aria-pressed={active} disabled={!ready || blocked || !hasInstrument}
          onClick={() => send(active ? { name: 'stop' } : { name: 'start', source: 'plugins' })}>{active ? 'Stop tracks' : 'Start tracks'}</button>
        <Bar id="volume" control="master" kind="master" value={meters?.volumeDb ?? -40} onChange={(db) => send({ name: 'volume', db })} />
        <LedMeter meters={meters} />
      </div>
      <div className="top-row">
        <Switcher label="Mood" name="moods" disabled={!ready} value={String(meters?.mood ?? 1)} options={moods.map((text, i) => ({ value: String(i), text }))}
          onChange={(index) => send({ name: 'mood', index: Number(index) })} />
        <button id="next-chord" disabled={!active} onClick={() => send({ name: 'nextChord' })}>Next chord</button>
        <div className="top-bars">
          <Bar id="speed" control="speed" kind="speed" note={speedText(meters)} value={Math.log2(meters?.speed ?? 1)} onChange={(value) => send({ name: 'speed', value: 2 ** value })} />
          <AllTracks kind="movement" meters={meters} />
          <AllTracks kind="brightness" meters={meters} />
        </div>
      </div>
      <p id="last-moved" role="status">
        {last ? <>Controller: {last.group} {last.label}{now && <strong>{now.text}</strong>}</>
          : muted ? 'The output is muted. The sound keeps running.'
          : playing && meters?.onlyKeys ? 'Only your keys play. Press Start tracks to add the other notes.'
          : ready ? 'Move a knob on the controller to see its value here.' : 'Choose an output in Setup first.'}
      </p>
    </header>
  );
}

function SessionBar({ rack, take }: { rack?: RackState; take: number }) {
  const [name, setName] = useState<string>();
  const text = name ?? rack?.session ?? '';
  const exists = rack?.sessions.includes(text.trim());
  return (
    <section className="session" aria-label="Session">
      <input id="session-name" type="text" maxLength={80} placeholder="Name of the session" aria-label="Name of the session" value={text} onChange={(e) => setName(e.target.value)} />
      <button id="save-session" disabled={!text.trim() || !!rack?.loading} onClick={() => { send({ name: 'saveSession', session: text.trim() }); setName(undefined); }}>{exists ? 'Save again' : 'Save'}</button>
      <Choice id="open-session" label="Open a session" hideLabel value="" placeholder={rack?.sessions.length ? 'Open a session' : 'No saved session'} disabled={!rack?.sessions.length || !!rack.loading}
        options={(rack?.sessions ?? []).map((s) => ({ value: s, text: s }))} onChange={(session) => { setName(undefined); send({ name: 'openSession', session }); }} />
      <button id="save-midi" disabled={take <= 0} title="The notes and controls since the last start" onClick={() => send({ name: 'saveMidi' })}>Save MIDI <span>{clock(take)}</span></button>
    </section>
  );
}

function App() {
  const [state, setState] = useState<AudioState>();
  const [meters, setMeters] = useState<Meters>();
  const [midi, setMidi] = useState<MidiState>();
  const [rack, setRack] = useState<RackState>();
  const [library, setLibrary] = useState<PluginState>();
  const [banks, setBanks] = useState<Bank[]>([]);
  const [controls, setControls] = useState<ControlState>();
  const [moved, setMoved] = useState<{ id: string; at: number }>();
  const [selected, setSelected] = useState(0);
  const [tab, setTab] = useState('play');
  const [synth, setSynth] = useState(0);
  const [costs, setCosts] = useState<Costs>();
  const [dev, setDev] = useState(localStorage.getItem('dev') === 'on');

  useEffect(() => {
    const removers = [listen<AudioState>('state', setState), listen<Meters>('meters', setMeters), listen<MidiState>('midi', setMidi), listen<RackState>('rack', setRack),
      listen<Bank[]>('banks', setBanks), listen<ControlState>('controls', setControls), listen<Costs>('costs', setCosts), listen<string>('moved', (id) => setMoved({ id, at: Date.now() })),
      listen<PluginState>('plugins', (news) => setLibrary((old) => ({ ...old, ...news })))];
    send({ name: 'state' });
    return () => removers.forEach((remove) => remove());
  }, []);
  useEffect(() => { send({ name: 'selectTrack', track: selected }); }, [selected]);

  // The meters arrive twenty times each second, so the glow and the display end by themselves.
  const since = moved ? Date.now() - moved.at : Infinity;
  const glowing = since < 900 ? moved?.id : undefined;
  const hardware = useMemo(() => ({ moved: glowing, state: controls, linked: new Set(controls?.controls.filter((c) => c.control).map((c) => c.id)) }), [glowing, controls]);

  if (!state) return <main><p>Connecting to the audio engine.</p></main>;
  const playing = meters?.playing ?? false;
  const ready = meters?.running ?? false;
  const mine = rack?.tracks[selected];
  return (
    <Hardware.Provider value={hardware}>
    <DevCosts.Provider value={dev ? costs : undefined}>
      <TopBar meters={meters} ready={ready} hasInstrument={rack?.tracks.some((t) => t.slots[0] || t.slots[4]) ?? false}
        last={since < 5000 ? controls?.controls.find((c) => c.id === moved?.id) : undefined} />
      <main>
        {state.testMode && <p className="notice">Test mode. No sound reaches the output.</p>}
        {state.error && <p className="error" role="alert">{state.error}</p>}
        {rack?.loading && <p id="loading" role="status">Loading {rack.loading}</p>}
        {rack?.error && <p className="error" role="alert">{rack.error}</p>}
        {rack?.notice && <p id="notice" role="status">{rack.notice}</p>}
        <Tabs.Root value={tab} onValueChange={setTab}>
          <div className="tab-row">
            <Tabs.List className="tabs" aria-label="Pages">
              {[['play', 'Play'], ['sounds', 'Surge sounds'], ['controller', 'Controller'], ['setup', 'Setup']].map(([value, text]) =>
                <Tabs.Trigger key={value} value={value} id={`tab-${value}`}>{text}</Tabs.Trigger>)}
            </Tabs.List>
            <button id="dev" aria-pressed={dev} title="Shows what each plugin costs" onClick={() => { localStorage.setItem('dev', dev ? 'off' : 'on'); setDev(!dev); }}>Dev</button>
            <SchemeSwitch />
          </div>
          {/* The keyboard must work on every page, so this page stays alive. */}
          <Tabs.Content value="play" className="page" forceMount>
            <SessionBar rack={rack} take={meters?.takeSeconds ?? 0} />
            {meters && <Tracks meters={meters} modes={state.modes} rack={rack} library={library} selected={selected} onSelect={setSelected} />}
            <MasterInserts rack={rack} library={library} />
            <Piano meters={meters} track={selected} instrument={mine && soundsOf(mine)} />
          </Tabs.Content>
          <Tabs.Content value="sounds" className="page">
            <Switcher label="Track" name="track-choice" value={String(selected)} options={[0, 1, 2, 3].map((i) => ({ value: String(i), text: `Track ${i + 1}` }))} onChange={(i) => setSelected(Number(i))} />
            <Switcher label="Synth" name="synth-choice" value={String(synth)} options={[{ value: '0', text: 'Synth 1' }, { value: '1', text: 'Synth 2' }]} onChange={(i) => setSynth(Number(i))} />
            {banks.length
              ? <SoundBrowser banks={banks} track={selected} slot={synth ? 4 : 0} current={mine?.soundIds[synth] ?? ''} ready={ready && !rack?.loading} />
              : <p>Install Surge XT, then scan for plugins in Setup.</p>}
          </Tabs.Content>
          <Tabs.Content value="controller" className="page"><ControllerPanel meters={meters} /></Tabs.Content>
          <Tabs.Content value="setup" className="page"><Setup state={state} library={library} midi={midi} playing={playing} source={meters?.source} ready={ready} /></Tabs.Content>
        </Tabs.Root>
        <dl className="readout">
          <div><dt>Time</dt><dd>{clock(meters?.seconds ?? 0)}</dd></div>
          <div><dt>Output peak</dt><dd>{(meters?.peakDb ?? -100) <= -100 ? 'Silent' : `${meters!.peakDb.toFixed(1)} dBFS`}</dd></div>
          <div><dt>Audio load</dt><dd>{(meters?.load ?? 0).toFixed(1)} %</dd></div>
          <div><dt>Dropouts</dt><dd id="dropouts">{meters?.dropouts ?? 0}</dd></div>
        </dl>
      </main>
      {dev && costs && <aside className="dev" aria-label="System readings">
        <span>Slowest block <strong>{costs.worstBlockMs.toFixed(1)}</strong> of {costs.budgetMs.toFixed(1)} ms</span>
        <span>App <strong>{costs.cores.toFixed(1)}</strong> of {costs.allCores} threads</span>
        <span>Memory <strong>{memoryText(costs.memoryMb)}</strong></span>
        <span>Audio load <strong>{(meters?.load ?? 0).toFixed(0)} %</strong></span>
        <span>Dropouts <strong>{meters?.dropouts ?? 0}</strong></span>
      </aside>}
    </DevCosts.Provider>
    </Hardware.Provider>
  );
}

createRoot(document.getElementById('root')!).render(<App />);
