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
  error: string;
}

export interface Meters {
  running: boolean;
  playing: boolean;
  source: 'tone' | 'drone' | 'plugins';
  mood: number;
  notes: 'chord' | 'one' | 'keys';
  sounding: number[];
  space: number;
  brightness: number;
  movement: number;
  muted: boolean;
  speed: number;
  volumeDb: number;
  peakDb: number;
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
  plugins?: { id: string; name: string; maker: string; instrument: boolean }[];
  skipped?: { file: string; name: string; reason: string }[];
}

export interface RackState { instrument: string; effect: string; loading: string; error: string; sound: string; sounds: string[] }

export type Command =
  | { name: 'state' | 'rescan' | 'stop' }
  | { name: 'start'; source: 'tone' | 'drone' | 'plugins' }
  | { name: 'mood'; index: number }
  | { name: 'panic' | 'scanPlugins' | 'cancelScan' }
  | { name: 'loadPlugin'; id: string }
  | { name: 'openPlugin' | 'removePlugin'; slot: number }
  | { name: 'retryPlugin'; file: string }
  | { name: 'mute'; value: boolean }
  | { name: 'notes'; value: Meters['notes'] }
  | { name: 'key'; note: number; down: boolean }
  | { name: 'space' | 'brightness' | 'movement'; value: number }
  | { name: 'nextChord' }
  | { name: 'sound'; sound: string }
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

export function listen<T>(id: 'state' | 'meters' | 'midi' | 'plugins' | 'rack', listener: (payload: T) => void): () => void {
  const token = backend.addEventListener(id, listener as (payload: never) => void);
  return () => backend.removeEventListener(token);
}
