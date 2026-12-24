import { useEffect, useRef, useState } from 'react';

import { type Meters, send } from './bridge';
import { noteName, TrackSign } from './controls';

const isBlack = (note: number) => [1, 3, 6, 8, 10].includes(note % 12);
const pianoNotes = Array.from({ length: 73 }, (_, i) => 24 + i); // C1 to C7, so the highest melody fits.

// The PC keyboard as two piano keyboards. The codes name positions, so any language layout works.
const pcKeys = new Map<string, number>();
const addRow = (first: number, codes: string) => codes.split(' ').forEach((code, i) => { if (code !== '-') pcKeys.set(code, first + i); });
addRow(33, 'KeyA'); // A1, below the first C.
addRow(36, 'KeyZ KeyS KeyX KeyD KeyC KeyV KeyG KeyB KeyH KeyN KeyJ KeyM Comma KeyL Period Semicolon Slash');
addRow(48, 'KeyQ Digit2 KeyW Digit3 KeyE KeyR Digit5 KeyT Digit6 KeyY Digit7 KeyU KeyI Digit9 KeyO Digit0 KeyP BracketLeft Equal BracketRight');

export function Piano({ meters, track, instrument }: { meters?: Meters; track: number; instrument?: string }) {
  const [hold, setHold] = useState(false);
  const [heldKeys, setHeldKeys] = useState<Record<number, number[]>>({}); // The held notes of each track.
  const held = heldKeys[track] ?? [];
  const setHeld = (notes: number[]) => setHeldKeys((all) => ({ ...all, [track]: notes }));
  const sounding = meters?.source === 'plugins' && meters.playing ? meters.tracks[track].sounding : [];
  // Every track has its own line on the keys, so two melodies stay apart.
  const lines = meters?.source === 'plugins' && meters.playing ? meters.tracks.map((t) => t.sounding) : [];
  const playing = meters?.playing ?? false;
  useEffect(() => { if (!playing) setHeldKeys({}); }, [playing]);

  // A key goes up on the track where it went down.
  const release = (note: number, on = track) => { if (!hold) send({ name: 'key', track: on, note, down: false }); };
  const press = (note: number) => {
    const down = !(hold && held.includes(note));
    if (hold) setHeld(down ? [...held, note] : held.filter((n) => n !== note));
    send({ name: 'key', track, note, down });
  };
  // The listeners stay for the whole session, so they read the newest functions from here.
  const [octave, setOctave] = useState(0);
  const live = useRef({ press, release, octave, track, ready: !!instrument });
  live.current = { press, release, octave, track, ready: !!instrument };
  useEffect(() => {
    const pressed = new Map<string, { note: number; track: number }>(); // Of each key, also after an octave or track change.
    const isDown = (key: { note: number; track: number }) => [...pressed.values()].some((k) => k.note === key.note && k.track === key.track);
    const onDown = (e: KeyboardEvent) => {
      const typing = e.target instanceof HTMLInputElement && e.target.type !== 'range';
      const inMenu = e.target instanceof Element && !!e.target.closest('.menu');
      if (typing || inMenu || e.ctrlKey || e.altKey || e.metaKey) return;
      if (e.code === 'PageUp' || e.code === 'PageDown') {
        e.preventDefault();
        if (!e.repeat) setOctave((o) => Math.max(-1, Math.min(3, o + (e.code === 'PageUp' ? 1 : -1))));
        return;
      }
      const base = pcKeys.get(e.code);
      if (base === undefined) return;
      e.preventDefault();
      if (e.repeat || pressed.has(e.code) || !live.current.ready) return;
      const key = { note: base + 12 * live.current.octave, track: live.current.track };
      const shared = isDown(key); // The two rows overlap.
      pressed.set(e.code, key);
      if (!shared) live.current.press(key.note);
    };
    const letGo = (code: string) => {
      const key = pressed.get(code);
      pressed.delete(code);
      if (key && !isDown(key)) live.current.release(key.note, key.track);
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
    Object.entries(heldKeys).forEach(([on, notes]) => notes.forEach((note) => send({ name: 'key', track: Number(on), note, down: false })));
    setHeldKeys({});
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
            className={isBlack(note) ? 'black' : 'white'}
            onPointerDown={(e) => { e.currentTarget.setPointerCapture(e.pointerId); press(note); }}
            onPointerUp={() => release(note)} onPointerCancel={() => release(note)}>
            {lines.map((notes, i) => notes.includes(note) && <span key={i} className="line" data-line={i + 1} style={{ top: `${4 + 17 * i}px` }}><TrackSign track={i} /></span>)}
            {note % 12 === 0 ? noteName(note) : ''}
          </button>
        ))}
      </div>
      <p className="keys-hint">{`PC keyboard: Z plays ${noteName(36 + 12 * octave)}, Q plays ${noteName(48 + 12 * octave)}. Page Up and Page Down change the octave. Esc mutes.`}</p>
    </div>
  );
}
