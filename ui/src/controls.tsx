import { Select, ToggleGroup } from 'radix-ui';
import { createContext, type ReactNode, useContext, useRef, useState } from 'react';

import { type ControlState, type Meters, send } from './bridge';

export const noteName = (note: number) => `${['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'][note % 12]}${Math.floor(note / 12) - 1}`;
export const clock = (seconds: number) => `${Math.floor(seconds / 60)}:${String(Math.floor(seconds % 60)).padStart(2, '0')}`;
export const moods = ['Luminous', 'Open', 'Suspended', 'Shadow', 'Veiled'];

const percent = (value: number) => `${Math.round(value * 100)} %`;
const signed = (db: number) => `${db > 0 ? '+' : ''}${db.toFixed(1)} dB`;
const lengthText = (value: number) => {
  const seconds = 0.1 * 120 ** value;
  return value > 0.995 ? 'Hold' : `${seconds.toFixed(seconds < 10 ? 1 : 0)} s`;
};

/** The range and the text of every control. A controller, a bar and the display use the same words. */
export const ranges = {
  level: { label: 'Level', min: -60, max: 6, step: 0.5, text: (v: number) => v <= -60 ? 'Off' : signed(v) },
  pan: { label: 'Pan', min: -1, max: 1, step: 0.05, text: (v: number) => Math.abs(v) < 0.01 ? 'Centre' : `${Math.round(Math.abs(v) * 100)} ${v < 0 ? 'L' : 'R'}` },
  density: { label: 'Density', min: 0, max: 1, step: 0.01, text: percent },
  length: { label: 'Note length', min: 0, max: 1, step: 0.01, text: lengthText },
  brightness: { label: 'Brightness', min: 0, max: 1, step: 0.01, text: percent },
  movement: { label: 'Movement', min: 0, max: 1, step: 0.01, text: percent },
  space: { label: 'Space', min: 0, max: 1, step: 0.01, text: percent },
  blend: { label: 'Blend', min: 0, max: 1, step: 0.01, text: (v: number) => v < 0.005 ? 'Synth 1' : v > 0.995 ? 'Synth 2' : `${Math.round((1 - v) * 100)} : ${Math.round(v * 100)}` },
  master: { label: 'Master volume', min: -40, max: 10, step: 0.5, text: (v: number) => v <= -40 ? 'Silent' : signed(v) },
  speed: { label: 'Speed', min: -2, max: 3, step: 0.25, text: (v: number) => `${Number((2 ** v).toFixed(2))}x` },
};
export type RangeKey = keyof typeof ranges;
export type TrackKey = 'level' | 'pan' | 'density' | 'length' | 'brightness' | 'movement' | 'space';
export const trackKeys: TrackKey[] = ['level', 'pan', 'density', 'length', 'brightness', 'movement', 'space'];

export const speedText = (meters?: Meters) => `${ranges.speed.text(Math.log2(meters?.speed ?? 1))}, ${Math.round(meters?.tempo ?? 100)} BPM`;

/** Finds the value of a control by the name that the controller uses, such as brightness2. */
export function reading(id: string, meters?: Meters): { fill: number; text: string } | undefined {
  if (!meters) return undefined;
  const of = (key: RangeKey, value: number) => ({ fill: (value - ranges[key].min) / (ranges[key].max - ranges[key].min), text: ranges[key].text(value) });
  const on = (value: boolean) => ({ fill: value ? 1 : 0, text: value ? 'On' : 'Off' });
  const [, key, number] = /^([a-z]+)(\d)$/.exec(id) ?? [];
  const track = meters.tracks[Number(number) - 1];
  if (track) return key === 'mute' || key === 'solo' ? on(track[key]) : of(key as TrackKey | 'blend', track[key as TrackKey | 'blend']);
  if (id === 'master') return of('master', meters.volumeDb);
  if (id === 'speed') return { ...of('speed', Math.log2(meters.speed)), text: speedText(meters) };
  if (id === 'mood') return { fill: meters.mood / (moods.length - 1), text: moods[meters.mood] };
  if (id === 'muteAll') return on(meters.muted);
  if (id === 'play') return on(meters.playing);
  return undefined;
}

/** The control that a hand on the controller moved last, and the controls that have a link. */
export const Hardware = createContext<{ moved?: string; linked: Set<string>; state?: ControlState }>({ linked: new Set() });

/** A slider with a lit bar behind its name and value. It glows while the controller moves it. */
export function Bar(props: { id?: string; control?: string; kind: RangeKey; label?: string; value: number; disabled?: boolean; note?: string; onChange: (value: number) => void; onDone?: () => void }) {
  const { moved, linked } = useContext(Hardware);
  const range = ranges[props.kind];
  const [dragged, setDragged] = useState<number>();
  const value = dragged ?? props.value;
  const place = Math.max(0, Math.min(1, (value - range.min) / (range.max - range.min)));
  const from = props.kind === 'pan' ? Math.min(0.5, place) : 0, to = props.kind === 'pan' ? Math.max(0.5, place) : place;
  const timer = useRef<ReturnType<typeof setTimeout>>(undefined);
  // The app answers twenty times each second.
  const done = () => { clearTimeout(timer.current); timer.current = setTimeout(() => { setDragged(undefined); props.onDone?.(); }, 250); };
  return (
    <label className="bar" data-live={(!!props.control && moved === props.control) || undefined} data-disabled={props.disabled || undefined}>
      <i style={{ left: `${from * 100}%`, width: `${(to - from) * 100}%` }} />
      <span>{props.label ?? range.label}{props.control && linked.has(props.control) && <b title="Linked to the controller" />}</span>
      <output>{props.note ?? range.text(value)}</output>
      <input id={props.id} type="range" min={range.min} max={range.max} step={range.step} value={value} disabled={props.disabled}
        onChange={(e) => { clearTimeout(timer.current); const next = Number(e.target.value); setDragged(next); props.onChange(next); }}
        onPointerUp={done} onKeyUp={done} onBlur={done} />
    </label>
  );
}

export function Choice(props: { id?: string; label: string; hideLabel?: boolean; value: string; placeholder?: string; options: { value: string; text: string }[]; disabled?: boolean; onChange: (value: string) => void }) {
  return (
    <div className="choice">
      {!props.hideLabel && <span>{props.label}</span>}
      <Select.Root value={props.value} disabled={props.disabled} onValueChange={props.onChange}>
        <Select.Trigger id={props.id} className="select" aria-label={props.label}
          onKeyDown={(e) => { if (e.key.length === 1 && e.key !== ' ') e.preventDefault(); /* Letters play the piano. They must not change the menu. */ }}>
          <Select.Value placeholder={props.placeholder ?? 'Choose'} />
          <Select.Icon className="caret"><i /></Select.Icon>
        </Select.Trigger>
        <Select.Portal>
          <Select.Content className="menu" position="popper" sideOffset={4}>
            <Select.Viewport>
              {props.options.map((o) => <Select.Item key={o.value} value={o.value} className="menu-item"><Select.ItemText>{o.text}</Select.ItemText></Select.Item>)}
            </Select.Viewport>
          </Select.Content>
        </Select.Portal>
      </Select.Root>
    </div>
  );
}

/** The number of a track in its own colour. The keyboard uses the same sign. */
export const TrackSign = ({ track }: { track: number }) => <i className="track-sign" style={{ background: `var(--tf-track${track + 1})` }}>{track + 1}</i>;

/** A row of buttons where one is on. */
export function Switcher(props: { label: string; name: string; value: string; options: { value: string; text: ReactNode }[]; disabled?: boolean; onChange: (value: string) => void }) {
  return (
    <ToggleGroup.Root type="single" className={`switcher ${props.name}`} aria-label={props.label} value={props.value} disabled={props.disabled}
      onValueChange={(value) => { if (value) props.onChange(value); }}>
      {props.options.map((o) => <ToggleGroup.Item key={o.value} value={o.value}>{o.text}</ToggleGroup.Item>)}
    </ToggleGroup.Root>
  );
}

const ledLevels = Array.from({ length: 24 }, (_, i) => -46 + 2 * i); // -46 to 0 dBFS.
const holdMs = 1500;

/** Shows the mix before the limiter, so it also shows when the mix is too loud. */
export function LedMeter({ meters }: { meters?: Meters }) {
  const held = useRef([{ db: -100, at: 0 }, { db: -100, at: 0 }]);
  const limited = useRef({ db: 0, at: 0 });
  const now = Date.now();
  const values = meters?.mixDb ?? [-100, -100];
  values.forEach((db, side) => { if (db >= held.current[side].db || now - held.current[side].at > holdMs) held.current[side] = { db, at: now }; });
  const limit = meters?.limitDb ?? 0;
  if (limit < -0.1 && (limit <= limited.current.db || now - limited.current.at > holdMs)) limited.current = { db: limit, at: now };
  const over = now - limited.current.at < holdMs;
  const top = Math.max(...held.current.map((h) => h.db));
  return (
    <div className="led-meter">
      <div aria-hidden="true">
        {values.map((db, side) => (
          <div key={side} className="leds">
            {ledLevels.map((level) => (
              <i key={level} className={`${level >= -2 ? 'over' : level >= -12 ? 'high' : ''}${db >= level || Math.floor(held.current[side].db / 2) * 2 === level ? ' lit' : ''}`} />
            ))}
          </div>
        ))}
      </div>
      <p><output id="mix-peak">{top <= -90 ? 'Silent' : `${top.toFixed(1)} dB`}</output>
        <output id="overload" className={over ? 'over' : ''}>{over ? `Too loud, limiter ${limited.current.db.toFixed(1)} dB` : 'No overload'}</output></p>
    </div>
  );
}

/** Moves one control of all tracks together. The differences between the tracks stay. */
export function AllTracks({ kind, meters }: { kind: 'movement' | 'brightness'; meters?: Meters }) {
  const start = useRef<number[]>(undefined);
  const values = meters?.tracks.map((t) => t[kind]) ?? [0];
  const mean = (list: number[]) => list.reduce((a, b) => a + b, 0) / list.length;
  return (
    <Bar id={`all-${kind}`} kind={kind} label={`${ranges[kind].label}, all`} value={mean(values)}
      onDone={() => { start.current = undefined; }}
      onChange={(value) => {
        const base = start.current ??= values;
        base.forEach((old, track) => send({ name: 'track', track, key: kind, value: Math.max(0, Math.min(1, value === 0 || value === 1 ? value : old + value - mean(base))) }));
      }} />
  );
}
