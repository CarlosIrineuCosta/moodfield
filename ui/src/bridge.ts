import '../../external/JUCE/modules/juce_gui_extra/native/typescript/webview-interop/dist/index.js';

export interface DeviceType { name: string; devices: string[] }

export interface AudioState {
  types: DeviceType[];
  type?: string;
  device?: string;
  rate?: number;
  buffer?: number;
  bits?: number;
  rates?: number[];
  buffers?: number[];
  testMode: boolean;
  modes: Mode[];
  error: string;
}

/** What a track can play. The app sends the list, so a new mode needs no change here. */
export interface Mode { id: string; text: string; density: boolean; length: boolean; styleLabel: string; styles: string[] }

export interface TrackMeters {
  notes: string;
  style: number;
  mute: boolean;
  solo: boolean;
  level: number;
  pan: number;
  space: number;
  movement: number;
  brightness: number;
  density: number;
  length: number;
  blend: number;
  peakDb: number;
  sounding: number[];
}

export interface Meters {
  running: boolean;
  playing: boolean;
  source: 'tone' | 'drone' | 'plugins';
  mood: number;
  onlyKeys: boolean;
  tracks: TrackMeters[];
  muted: boolean;
  speed: number;
  tempo: number; // BPM, for the plugins.
  takeSeconds: number; // What Save MIDI would write.
  volumeDb: number;
  peakDb: number;
  mixDb: number[]; // Left and right, before the limiter.
  limitDb: number; // What the limiter takes away.
  load: number;
  dropouts: number;
  seconds: number;
}

export interface MidiState {
  ports: { name: string; open: boolean; count: number }[];
  recent: { port: string; text: string; raw: string }[];
}

export interface PluginState {
  scanning: boolean;
  current: string;
  seconds: number;
  done: number;
  total: number;
  // The app sends the lists only when they change.
  plugins?: { id: string; name: string; maker: string; instrument: boolean; kind: string }[];
  skipped?: { file: string; name: string; reason: string }[];
}

export interface RackState {
  // Five slots: the synth, two effects, the reverb and the second synth. The first slot of the master stays empty. A missing plugin is saved, but it did not load.
  tracks: { sounds: string[]; soundIds: string[]; slots: string[]; missing: string[]; spaceLink: string; learningSpace: boolean }[];
  master: string[];
  masterMissing: string[];
  loading: string;
  error: string;
  notice: string;
  session: string;
  sessions: string[];
}

/** The work of one plugin in the last second. The cores are for its own threads, outside the audio. */
export interface Cost { meanMs: number; worstMs: number; cores: number; memoryMb: number }
export interface Costs { budgetMs: number; worstBlockMs: number; cores: number; allCores: number; memoryMb: number; tracks: Cost[][]; master: Cost[] }

export interface Bank { name: string; sounds: { id: string; name: string; maker: string }[] }

export interface ControlState {
  controls: { id: string; group: string; label: string; knob: boolean; control: string }[];
  learning: number; // The control that waits for a touch, or -1.
}

export type Command =
  | { name: 'state' | 'rescan' | 'stop' }
  | { name: 'start'; source: 'tone' | 'drone' | 'plugins' }
  | { name: 'mood'; index: number }
  | { name: 'panic' | 'scanPlugins' | 'cancelScan' }
  | { name: 'loadPlugin'; track: number; slot: number; id: string; master?: boolean }
  | { name: 'openPlugin' | 'removePlugin'; track: number; slot: number; master?: boolean }
  | { name: 'learnSpace' | 'selectTrack'; track: number }
  | { name: 'retryPlugin'; file: string }
  | { name: 'mute'; value: boolean }
  | { name: 'track'; track: number; key: 'notes'; value: string }
  | { name: 'track'; track: number; key: 'style'; value: number }
  | { name: 'track'; track: number; key: 'mute' | 'solo'; value: boolean }
  | { name: 'track'; track: number; key: 'level' | 'pan' | 'space' | 'movement' | 'brightness' | 'density' | 'length' | 'blend'; value: number }
  | { name: 'saveSession' | 'openSession'; session: string }
  | { name: 'key'; track: number; note: number; down: boolean }
  | { name: 'nextChord' | 'saveMidi' }
  | { name: 'sound'; track: number; slot: number; sound: string }
  | { name: 'learn'; control: number; all: boolean }
  | { name: 'skipLearn' | 'stopLearn' }
  | { name: 'forgetControl'; control: number }
  | { name: 'speed'; value: number }
  | { name: 'volume'; db: number }
  | { name: 'open'; type: string; device: string; rate?: number; buffer?: number };

interface Backend {
  addEventListener(id: string, listener: (payload: never) => void): unknown;
  removeEventListener(token: unknown): void;
  emitEvent(id: string, payload: unknown): void;
}

const backend = (window as unknown as { __JUCE__: { backend: Backend } }).__JUCE__.backend;

export const send = (command: Command) => backend.emitEvent('command', command);

export function listen<T>(id: 'state' | 'meters' | 'midi' | 'plugins' | 'rack' | 'banks' | 'controls' | 'moved' | 'schemes' | 'costs', listener: (payload: T) => void): () => void {
  const token = backend.addEventListener(id, listener as (payload: never) => void);
  return () => backend.removeEventListener(token);
}
