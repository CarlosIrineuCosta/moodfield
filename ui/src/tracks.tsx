import { Popover } from 'radix-ui';
import { createContext, memo, useContext, useEffect, useMemo, useState } from 'react';

import { type Cost, type Costs, type Meters, type Mode, type PluginState, type RackState, send } from './bridge';
import { Bar, Choice, noteName, trackKeys, TrackSign } from './controls';

type Plugin = NonNullable<PluginState['plugins']>[number];

// Fx|Dynamics - Multiband becomes Dynamics - Multiband.
export const kindOf = (p: { kind: string; instrument: boolean }) => p.instrument ? 'Instrument' : p.kind.split('|').slice(1).join(', ') || 'Other';

// Short names hide what a plugin is. A search for the usual word must find it too.
const alsoCalled: [RegExp, string][] = [
  [/^(R(Bass|Channel|Compressor|DeEsser|EQ|Verb|Vox)|REQ|Renaissance)/, 'renaissance'],
  [/^(MetaFlanger|MondoMod|Doubler|Reel ADT|Kaleidoscopes)/, 'chorus'],
  [/^(Doubler|Reel ADT)/, 'double'],
  [/^(REQ|Q\d|H-EQ|F6|GEQ|PuigTec|V-EQ|API-550|API-560|SSLEQ)/, 'equalizer eq'],
  [/^(C1|C4|C6|RCompressor|CLA-\d|dbx-160|API-2500|H-Comp|V-Comp|PuigChild|SSLComp)/, 'compressor'],
  [/^(L1|L2|L3)/, 'limiter maximizer'],
  [/^H-/, 'hybrid'],
  [/^(S1|Center|PS22)/, 'stereo imager width'],
];
const otherNames = (name: string) => alsoCalled.filter(([pattern]) => pattern.test(name)).map(([, words]) => words).join(' ');

/** Names that start with the word come first, then other names of the plugin, then the maker and type. */
export function findPlugins(plugins: Plugin[], search: string) {
  const words = search.toLowerCase().split(/\s+/).filter(Boolean);
  if (!words.length) return plugins;
  const rank = (p: Plugin) => {
    const name = p.name.toLowerCase();
    return name.startsWith(words[0]) ? 0 : otherNames(p.name).split(' ').some((o) => o.startsWith(words[0])) ? 1 : name.includes(words[0]) ? 2 : 3;
  };
  return plugins
    .filter((p) => words.every((word) => `${p.name} ${p.maker} ${kindOf(p)} ${otherNames(p.name)}`.toLowerCase().includes(word)))
    .map((p) => ({ p, rank: rank(p) })).sort((a, b) => a.rank - b.rank).map((x) => x.p);
}

const plainName = (name: string) => name.replace(/ (Mono\/Stereo|Mono|Stereo)$/, '');

/** A track is stereo, so the menu shows one version of each plugin and no surround versions. */
function forTracks(plugins: Plugin[]) {
  const names = new Set(plugins.map((p) => p.name));
  return plugins.flatMap((p) => {
    if (/(\d\.\d|Quad)/.test(p.name.split(' ').at(-1)!)) return [];
    const base = p.name.replace(/ (Mono\/Stereo|Mono)$/, '');
    if (base !== p.name && (names.has(`${base} Stereo`) || names.has(base) || (p.name.endsWith(' Mono') && names.has(`${base} Mono/Stereo`)))) return [];
    return [{ plugin: p, title: plainName(p.name) }];
  });
}

const PluginMenu = memo(function PluginMenu({ plugins, instrument, start, onPick }: { plugins: Plugin[]; instrument: boolean; start: string; onPick: (id: string) => void }) {
  const [search, setSearch] = useState('');
  const fitting = useMemo(() => forTracks(plugins.filter((p) => p.instrument === instrument)), [plugins, instrument]);
  const groupOf = (p: Plugin) => instrument ? p.maker : kindOf(p);
  const groups = useMemo(() => [...new Set(fitting.map((x) => groupOf(x.plugin)))].sort(), [fitting]);
  const [group, setGroup] = useState(groups.includes(start) ? start : '');
  useEffect(() => { document.querySelector('.groups [aria-pressed="true"]')?.scrollIntoView({ block: 'center' }); }, []);
  const titles = new Map(fitting.map((x) => [x.plugin.id, x.title]));
  const shown = findPlugins(fitting.map((x) => x.plugin), search).filter((p) => search.trim() || !group || groupOf(p) === group);
  return (
    <>
      <input className="plugin-search" type="search" placeholder="Search" aria-label="Search plugins" value={search} onChange={(e) => setSearch(e.target.value)} />
      <div className="picker">
        <div className="groups" role="group" aria-label="Categories">
          {['', ...groups].map((g) => <button key={g} aria-pressed={!search.trim() && g === group} onClick={() => { setGroup(g); setSearch(''); }}>{g || 'All'}</button>)}
        </div>
        <div className="found" role="group" aria-label="Plugins">
          {shown.map((p) => <button key={p.id} data-plugin={p.name} title={`${p.maker}, ${kindOf(p)}`} onClick={() => onPick(p.id)}>{titles.get(p.id)}</button>)}
          {!shown.length && <p>{plugins.length ? 'No plugin has this name.' : 'Scan for plugins in Setup.'}</p>}
        </div>
      </div>
    </>
  );
});

/** The readings for the dev view, or nothing while it is off. */
export const DevCosts = createContext<Costs | undefined>(undefined);
export const memoryText = (mb: number) => mb >= 1000 ? `${(mb / 1024).toFixed(1)} GB` : `${Math.round(mb)} MB`;

function CostLine({ cost, budget }: { cost?: Cost; budget: number }) {
  if (!cost || !budget) return null;
  const share = (ms: number) => `${(100 * ms / budget).toFixed(1)} %`;
  return <p className="cost" title="Share of one audio buffer, its worst moment, how many processor threads it keeps busy outside the audio, and the memory that it took while it loaded">
    {share(cost.meanMs)}, worst {share(cost.worstMs)}<br />{cost.cores.toFixed(2)} threads, {memoryText(cost.memoryMb)}</p>;
}

/** One plugin place. It opens a menu to choose, open or remove the plugin. */
function Slot(props: { label: string; name?: string; missing?: string; track: number; slot: number; master?: boolean; library?: PluginState; link?: { name: string; learning: boolean } }) {
  const { track, slot, master, name, link } = props;
  const [open, setOpen] = useState(false);
  const costs = useContext(DevCosts);
  const id = master ? `master-${slot}` : `slot-${track}-${slot}`;
  const act = (command: Parameters<typeof send>[0]) => { send(command); setOpen(false); };
  return (
    <div className="slot">
      <Popover.Root open={open} onOpenChange={setOpen}>
        <Popover.Trigger id={id} className={name ? 'assign' : 'assign empty'}>
          <span>{props.label}</span><strong title={name}>{name ? plainName(name) : (props.missing ? `${props.missing} is missing` : 'Empty')}</strong>
        </Popover.Trigger>
        <Popover.Portal>
          <Popover.Content className="menu plugin-menu" align="start" sideOffset={4} collisionPadding={8}>
            {(name || props.missing) && <div className="row">
              <button className="slot-remove" onClick={() => act({ name: 'removePlugin', track, slot, master })}>Remove {name || props.missing}</button>
              {name && link && <button className="learn-space" aria-pressed={link.learning} onClick={() => send({ name: 'learnSpace', track })}>{link.learning ? 'Stop' : 'Learn Space'}</button>}
            </div>}
            {name && link && <p className="space-link" role="status">
              {link.learning ? 'Open the window of the plugin and move the control that Space must follow.'
                : link.name ? `Space moves "${link.name}".` : 'This plugin has no known mix control. Space mixes the sound before and after it.'}
            </p>}
            <PluginMenu plugins={props.library?.plugins ?? []} instrument={slot === 0 || slot === 4} start={link ? 'Reverb' : ''}
              onPick={(plugin) => act({ name: 'loadPlugin', track, slot, id: plugin, master })} />
          </Popover.Content>
        </Popover.Portal>
      </Popover.Root>
      <button className="open-window" disabled={!name} aria-label={`Open the window of ${name || props.label}`} onClick={() => send({ name: 'openPlugin', track, slot, master })}>Open</button>
      {name && costs && <CostLine cost={(master ? costs.master : costs.tracks[track])[slot]} budget={costs.budgetMs} />}
    </div>
  );
}

/** The names of the sounds that a track plays. */
export const soundsOf = (track: RackState['tracks'][number]) => [0, 4].map((slot, i) => track.sounds[i] || track.slots[slot]).filter(Boolean).join(' + ');

export function Tracks({ meters, modes, rack, library, selected, onSelect }: { meters: Meters; modes: Mode[]; rack?: RackState; library?: PluginState; selected: number; onSelect: (track: number) => void }) {
  return (
    <section className="tracks" aria-label="Tracks">
      {meters.tracks.map((track, i) => {
        const mine = rack?.tracks[i];
        const mode = modes.find((m) => m.id === track.notes);
        const place = (label: string, slot: number) => (
          <Slot key={slot} label={label} name={mine?.slots[slot]} missing={mine?.missing[slot]} track={i} slot={slot} library={library}
            link={slot === 3 && mine ? { name: mine.spaceLink, learning: mine.learningSpace } : undefined} />
        );
        const works = { density: !!mode?.density, length: !!mode?.length, space: !!mine?.slots[3] };
        return (
          <div key={i} className={i === selected ? 'strip selected' : 'strip'}>
            <button className="pick" aria-pressed={i === selected} onClick={() => onSelect(i)}>
              <TrackSign track={i} /><strong>Track {i + 1}</strong>
              <span>{mine ? soundsOf(mine) || 'Empty' : 'Empty'}</span>
            </button>
            <div className="meter" aria-hidden="true"><div style={{ transform: `scaleX(${Math.max(0, Math.min(1, (track.peakDb + 60) / 54))})` }} /></div>
            <p className="sounding">{track.sounding.map(noteName).join(' ') || 'Silent'}</p>
            <div className="switches">
              <button className="track-mute" aria-pressed={track.mute} onClick={() => send({ name: 'track', track: i, key: 'mute', value: !track.mute })}>Mute</button>
              <button className="track-solo" aria-pressed={track.solo} onClick={() => send({ name: 'track', track: i, key: 'solo', value: !track.solo })}>Solo</button>
            </div>
            <div className="mode">
              <Choice id={`notes-${i}`} label={`Notes of track ${i + 1}`} hideLabel value={track.notes} options={modes.map((m) => ({ value: m.id, text: m.text }))}
                onChange={(value) => send({ name: 'track', track: i, key: 'notes', value })} />
              {!!mode?.styles.length && <Choice id={`style-${i}`} label={`${mode.styleLabel}, track ${i + 1}`} hideLabel value={String(track.style)} options={mode.styles.map((text, n) => ({ value: String(n), text }))}
                onChange={(value) => send({ name: 'track', track: i, key: 'style', value: Number(value) })} />}
            </div>
            <div className="bars">
              {trackKeys.map((key) => (
                <Bar key={key} id={`${key}-${i}`} control={`${key}${i + 1}`} kind={key} value={track[key]} note={key === 'space' && !works.space ? 'No reverb' : undefined} disabled={key in works && !works[key as keyof typeof works]}
                  onChange={(value) => send({ name: 'track', track: i, key, value })} />
              ))}
            </div>
            {place('Synth 1', 0)}
            {place('Synth 2', 4)}
            <Bar id={`blend-${i}`} control={`blend${i + 1}`} kind="blend" value={track.blend} disabled={!mine?.slots[0] || !mine.slots[4]} note={mine?.slots[0] && mine.slots[4] ? undefined : 'Needs two synths'}
              onChange={(value) => send({ name: 'track', track: i, key: 'blend', value })} />
            {['Effect 1', 'Effect 2', 'Reverb'].map((label, n) => place(label, n + 1))}
          </div>
        );
      })}
    </section>
  );
}

export function MasterInserts({ rack, library }: { rack?: RackState; library?: PluginState }) {
  return (
    <section className="master" aria-label="Master effects">
      <h2>Master</h2>
      {[1, 2, 3].map((slot) => <Slot key={slot} label={`Insert ${slot}`} name={rack?.master[slot]} missing={rack?.masterMissing[slot]} track={0} slot={slot} master library={library} />)}
    </section>
  );
}
