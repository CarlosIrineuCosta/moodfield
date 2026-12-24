import { useEffect, useState } from 'react';

import { listen } from './bridge';
import { Switcher } from './controls';
import builtIn from './schemes.json';

interface Scheme { id: string; name: string; dark: boolean; colours: Record<string, string> }

const tokens = ['ground', 'panel', 'card', 'line', 'ink', 'ink-soft', 'accent', 'on-accent', 'fader', 'fader-edge', 'level', 'high', 'over',
  'danger', 'on-danger', 'danger-ink', 'track1', 'track2', 'track3', 'track4', 'on-track'];

/** Adds the player's own file. An entry with a known id changes only the colours that it names. A new one starts from Ocean. */
function merge(own: unknown): Scheme[] {
  const all: Scheme[] = builtIn.map((s) => ({ ...s, colours: { ...s.colours } as Record<string, string> }));
  for (const item of Array.isArray(own) ? own as Partial<Scheme>[] : []) {
    if (typeof item?.id !== 'string') continue;
    const known = all.find((s) => s.id === item.id);
    const scheme = known ?? { ...all[0], id: item.id, name: item.id, colours: { ...all[0].colours } };
    if (typeof item.name === 'string') scheme.name = item.name;
    if (typeof item.dark === 'boolean') scheme.dark = item.dark;
    for (const [key, value] of Object.entries(item.colours ?? {}))
      if (tokens.includes(key) && /^#[0-9a-f]{6}$/i.test(value)) scheme.colours[key] = value;
    if (!known) all.push(scheme);
  }
  return all;
}

function apply(scheme: Scheme) {
  const { style, dataset } = document.documentElement;
  dataset.skin = scheme.id;
  style.colorScheme = scheme.dark ? 'dark' : 'light';
  for (const token of tokens)
    if (scheme.colours[token]) style.setProperty(`--tf-${token}`, scheme.colours[token]);
    else style.removeProperty(`--tf-${token}`);
}

const find = (all: Scheme[], id: string | null) => all.find((s) => s.id === id) ?? all[0];
apply(find(merge([]), localStorage.getItem('skin')));

export function SchemeSwitch() {
  const [all, setAll] = useState(() => merge([]));
  const [id, setId] = useState(localStorage.getItem('skin') ?? all[0].id);
  useEffect(() => listen<unknown>('schemes', (own) => setAll(merge(own))), []);
  const scheme = find(all, id);
  useEffect(() => apply(scheme), [scheme]);
  return <Switcher label="Colours" name="skins" value={scheme.id} options={all.map((s) => ({ value: s.id, text: s.name }))}
    onChange={(next) => { localStorage.setItem('skin', next); setId(next); }} />;
}
