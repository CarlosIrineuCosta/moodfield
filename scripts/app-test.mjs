// Drives the real app through its screen in test mode. No sound reaches the output.
// Usage: node scripts/app-test.mjs <part of the device name> [seconds] [screenshot.png] [basics|plugins]
// Without a part it runs both. They run together, except on an ASIO device, which only one app can use.
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { copyFileSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const [device, seconds = '20', shot = '', part] = process.argv.slice(2);
if (!device) throw new Error('Name an output device');
if (!part) {
  const start = async (name) => {
    const child = spawn(process.execPath, [fileURLToPath(import.meta.url), device, seconds, shot, name]);
    let text = '';
    for (const stream of [child.stdout, child.stderr]) stream.on('data', (piece) => { text += piece; });
    const [code] = await once(child, 'close');
    console.log(`== ${name} ==\n${text.trim()}`);
    return code;
  };
  const codes = /asio/i.test(device) ? [await start('basics'), await start('plugins')] : await Promise.all(['basics', 'plugins'].map(start));
  process.exit(codes.some((code) => code !== 0) ? 1 : 0);
}
const basics = part === 'basics';
const root = dirname(dirname(fileURLToPath(import.meta.url)));
const data = join(root, '.cache', `app-test-${part}`);
rmSync(data, { recursive: true, force: true });
mkdirSync(data, { recursive: true });
// Open the test window where the player keeps the app.
const place = join(root, 'userdata', 'window.txt');
if (existsSync(place)) copyFileSync(place, join(data, 'window.txt'));

// Fake plugins that crash, hang or contain nothing, and one real plugin if there is one.
const fakes = join(data, 'plugins');
mkdirSync(fakes);
for (const name of ['moodfield-test-crash', 'moodfield-test-hang', 'not-a-plugin']) writeFileSync(join(fakes, `${name}.vst3`), 'test');
const installed = join(process.env.CommonProgramFiles, 'VST3');
const real = ['Surge XT', 'Surge XT Effects'].map((name) => join(installed, 'Surge Synth Team', `${name}.vst3`)).filter((file) => existsSync(file));

const port = basics ? 9333 : 9334;
const app = spawn(join(root, 'build/app/moodfield_artefacts/Release/Moodfield.exe'), ['--test-mode', '--inject-midi'], {
  cwd: data,
  env: {
    ...process.env,
    MOODFIELD_DATA_DIR: data,
    MOODFIELD_VST3_DIRS: (basics ? [fakes, ...real] : real).join(';'),
    MOODFIELD_SCAN_LIMIT_SECONDS: '15',
    WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: `--remote-debugging-port=${port}`,
  },
});
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
let failed = false;
const check = (ok, what) => { console.log(`${ok ? 'ok    ' : 'FAILED'} ${what}`); failed ||= !ok; };

try {
  let page;
  for (let i = 0; i < 60 && !page; ++i) {
    await sleep(250);
    const pages = await fetch(`http://127.0.0.1:${port}/json`).then((r) => r.json()).catch(() => []);
    page = pages.find((p) => p.type === 'page' && p.title === 'Moodfield');
  }
  if (!page) throw new Error('The screen did not open');

  const socket = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((resolve, reject) => { socket.onopen = resolve; socket.onerror = reject; });
  let id = 0;
  const waiting = new Map();
  const requests = [];
  socket.onmessage = ({ data: text }) => {
    const message = JSON.parse(text);
    if (message.method === 'Network.requestWillBeSent') requests.push(message.params.request.url);
    waiting.get(message.id)?.(message.result);
  };
  const call = (method, params = {}) => new Promise((resolve) => {
    waiting.set(++id, resolve);
    socket.send(JSON.stringify({ id, method, params }));
  });
  const run = async (expression) =>
    (await call('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true })).result.value;
  const until = async (expression, ms = 5000) => {
    for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await run(expression)) return true;
    return false;
  };
  const button = `document.querySelector('#tone')`;
  const peak = async () => {
    const text = await run(`document.querySelectorAll('dd')[1].textContent`);
    return text === 'Silent' ? -Infinity : parseFloat(text);
  };
  const setVolume = (db) => run(`(() => {
    const slider = document.querySelector('#volume');
    Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(slider, ${db});
    slider.dispatchEvent(new Event('input', { bubbles: true }));
    slider.dispatchEvent(new FocusEvent('focusout', { bubbles: true }));
  })()`);

  await call('Network.enable');
  check(await until(`!!${button}`), 'the screen shows the controls');
  check(await run(`${button}.disabled`), 'the button is disabled before a device is chosen');

  check(await until(`document.querySelector('.messages li')?.textContent.includes('Note on')`), 'the MIDI monitor shows the latest message first');
  check(await run(`document.querySelectorAll('.messages li')[1].textContent.includes('CC 7 = 64, channel 1')`), 'the MIDI monitor shows a CC message');
  console.log(`       MIDI ports: ${await run(`[...document.querySelectorAll('.ports li')].map((li) => li.textContent).join(' | ')`)}`);

  const chosen = await run(`(() => {
    const select = document.querySelector('select');
    const option = [...select.options].find((o) => o.text.toLowerCase().includes(${JSON.stringify(device.toLowerCase())}));
    if (!option) return 'not found in: ' + [...select.options].map((o) => o.text).join(' | ');
    Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, 'value').set.call(select, option.value);
    select.dispatchEvent(new Event('change', { bubbles: true }));
    return option.text;
  })()`);
  console.log(`       device: ${chosen}`);
  check(await until(`!${button}.disabled`, 8000), 'the device opens');
  console.log(`       format: ${await run(`[...document.querySelectorAll('select')].slice(1).map((s) => s.selectedOptions[0]?.text).join(', ')`)}`);

  let level = -Infinity;
  if (basics) {
  await run(`${button}.click()`);
  check(await until(`${button}.textContent.startsWith('Stop')`), 'the button starts the tone');
  await sleep(1000);
  level = await peak();
  check(Math.abs(level + 56) < 0.5, `the volume starts at -20 dB (peak ${level} dBFS)`);
  await setVolume(0);
  await sleep(500);
  level = await peak();
  check(Math.abs(level + 36) < 0.5, `the tone is -36 dBFS at full volume (${level})`);
  await setVolume(-60);
  await sleep(500);
  check((await peak()) === -Infinity, 'the lowest volume is silent');
  await setVolume(-10);

  await call('Page.reload');
  await sleep(1500);
  check(await until(`${button}?.textContent.startsWith('Stop')`), 'the tone continues after the screen reloads');
  const fonts = await run(`document.fonts.ready.then(() => ['500 16px Montserrat', '400 16px Roboto'].every((f) => document.fonts.check(f)))`);
  check(fonts, 'both fonts load');
  const outside = requests.filter((url) => !/^(https:\/\/juce\.backend|data:|blob:)/.test(url));
  check(outside.length === 0, `no request leaves the app ${outside.join(' ')}`);

  await sleep(Math.max(0, Number(seconds) * 1000 - 3500));
  const dropouts = await run(`document.querySelector('#dropouts').textContent`);
  check(dropouts === '0', `no dropout (${dropouts})`);
  await run(`${button}.click()`);
  check(await until(`${button}.textContent.startsWith('Start')`), 'the button stops the tone');
  await sleep(300);
  check(await until(`document.querySelectorAll('dd')[1].textContent === 'Silent'`), 'the output is silent after the fade');

  const drone = `document.querySelector('#drone')`;
  await run(`${drone}.click()`);
  check(await until(`${drone}.textContent.startsWith('Stop')`), 'the drone preview starts');
  await run(`document.querySelectorAll('.mood')[3].click()`);
  check(await until(`document.querySelectorAll('.mood')[3].getAttribute('aria-pressed') === 'true'`), 'the mood changes');
  await sleep(8000);
  level = -Infinity;
  for (let i = 0; i < 20; ++i) { level = Math.max(level, await peak()); await sleep(100); }
  check(level > -50 && level < -16, `the drone level is safe (${level} dBFS)`);
  check(await run(`document.querySelector('#dropouts').textContent`) === '0', `no dropout in the drone, audio load ${await run(`document.querySelectorAll('dd')[2].textContent`)}`);
  if (shot) writeFileSync(shot, Buffer.from((await call('Page.captureScreenshot')).data, 'base64'));

  await call('Input.dispatchKeyEvent', { type: 'keyDown', key: 'Escape', code: 'Escape', windowsVirtualKeyCode: 27 });
  await sleep(300);
  await peak();
  check((await peak()) === -Infinity, 'the Escape key mutes');
  check(await run(`${drone}.textContent.startsWith('Stop')`), 'the drone keeps running behind the mute');
  await call('Input.dispatchKeyEvent', { type: 'keyDown', key: 'Escape', code: 'Escape', windowsVirtualKeyCode: 27 });
  await sleep(300);
  check((await peak()) === -Infinity, 'a second Escape does not unmute');
  await run(`document.querySelector('#mute').click()`);
  await sleep(500);
  check((await peak()) > -60, 'the sound returns after unmute');
  await run(`document.querySelector('#mute').click()`);
  await sleep(400);
  check((await peak()) === -Infinity, 'the Mute button mutes');
  await run(`document.querySelector('#mute').click()`);
  await run(`(() => {
    const slider = document.querySelector('#speed');
    Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(slider, 3);
    slider.dispatchEvent(new Event('input', { bubbles: true }));
  })()`);
  check(await until(`document.querySelector('.tone output').textContent === '8x'`), 'the speed control works');
  await sleep(1000);
  await run(`document.querySelector('#panic').click()`);
  await sleep(300);
  check((await peak()) === -Infinity, 'Panic silences the drone and its reverb');
  await run(`${drone}.click()`);
  check(await until(`${drone}.textContent.startsWith('Stop')`), 'the drone can start after Panic');

  // The drone still plays, so this also shows that a scan does not disturb the sound.
  await run(`document.querySelector('#scan').click()`);
  check(await until(`!!document.querySelector('#cancel-scan')`), 'the plugin scan starts');
  const scanned = `document.querySelector('.skipped')?.children.length === 3 && !!document.querySelector('#scan')`;
  check(await until(scanned, 90000), 'the scan continues after a crash, a hang and a bad file');
  const reasons = await run(`document.querySelector('.skipped')?.innerText ?? ''`);
  check(reasons.includes('Crashed') && reasons.includes('Took too long') && reasons.includes('No plugin found'), 'each skipped file shows its reason');
  check((await run(`document.querySelector('#scan-status').textContent`)).startsWith(`${real.length} `), `the scan finds ${real.length} real plugins`);
  await run(`document.querySelector('.skipped button').click()`);
  check(await until(`!!document.querySelector('#cancel-scan')`), 'a skipped file can be tried again');
  check(await until(scanned, 20000), 'a failed retry returns to the skip list');
  await run(`document.querySelector('#scan').click()`);
  await sleep(500);
  check(await run(`!!document.querySelector('#scan')`), 'a second scan has nothing to do');
  check((await run(`document.querySelector('#scan-status').textContent`)).startsWith(`${real.length} `), 'a second scan forgets no plugin');
  check(readFileSync(join(data, 'plugins.xml'), 'utf8').includes('SKIPPED'), 'the plugin list is saved');
  check((await run(`document.querySelector('#dropouts').textContent`)) === '0', 'no dropout during the scan');
  } else if (real.length === 2) {
    await setVolume(-10);
  await run(`(() => {
    const slider = document.querySelector('#speed');
    Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(slider, 3);
    slider.dispatchEvent(new Event('input', { bubbles: true }));
  })()`);
    await run(`document.querySelector('#scan').click()`);
    check(await until(`document.querySelector('#scan-status').textContent.startsWith('2 ')`, 60000), 'the scan finds both plugins');
    const plugins = `document.querySelector('#plugins')`;
    const load = (name) => run(`document.querySelector('[aria-label="Load ${name}"]').click()`);
    check(await run(`${plugins}.disabled`), 'the plugins cannot start before an instrument is loaded');
    await run(`document.querySelector('.sound').click()`);
    check(await until(`document.querySelector('#slot-instrument').textContent === 'Surge XT'`, 30000), 'a sound loads its synth');
    check(await until(`${plugins}.textContent.startsWith('Stop')`), 'the sound plays at once');
    await run(`${plugins}.click()`);
    await sleep(500);
    await load('Surge XT Effects');
    check(await until(`document.querySelector('#slot-effect').textContent === 'Surge XT Effects'`, 30000), 'the effect loads');
    await run(`document.querySelectorAll('.rack button:first-of-type').forEach((b) => b.click())`);
    await sleep(4000);
    await run(`${plugins}.click()`);
    level = -Infinity;
    for (let i = 0; i < 200 && level <= -60; ++i) { await sleep(100); level = Math.max(level, await peak()); }
    check(level > -60, `the plugins make sound (${level} dBFS)`);
    const shown = `document.querySelector('#sounding').textContent`;
    const names12 = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'];
    const chordNotes = async () => ((await run(shown)).split(' plays ')[1] ?? '').split(/\s+/).filter(Boolean);
    const moodButton = (i) => `document.querySelectorAll('.mood')[${i}]`;
    for (let mood = 0; mood < 5; ++mood) {
      const name = await run(`${moodButton(mood)}.textContent`);
      await run(`${moodButton(mood)}.click()`);
      await sleep(1500);
      const seen = new Set();
      let fewest = 99, clash = false;
      for (let i = 0; i < 25; ++i) {
        const now = await chordNotes();
        fewest = Math.min(fewest, now.length);
        seen.add(now.join(' '));
        const classes = now.map((n) => names12.indexOf(n.replace(/-?\d+$/, '')));
        clash ||= classes.some((a) => classes.includes((a + 1) % 12));
        await sleep(200);
      }
      check(fewest >= 3 && seen.size >= 3 && !clash, `${name} plays moving chords without a minor second (${seen.size} chords, ${fewest} notes or more)`);
    }
    for (let i = 0; i < 10; ++i) { level = Math.max(level, await peak()); await sleep(100); }
    console.log(`       plugins: peak ${level} dBFS, load ${await run(`document.querySelectorAll('dd')[2].textContent`)}, dropouts ${await run(`document.querySelector('#dropouts').textContent`)}`);
    if (shot) writeFileSync(shot.replace('.png', '-plugins.png'), Buffer.from((await call('Page.captureScreenshot')).data, 'base64'));
    const names = await run(`[...document.querySelectorAll('.sound')].map((b) => b.textContent)`);
    for (const [i, name] of names.entries()) {
      await run(`document.querySelectorAll('.sound')[${i}].click()`);
      await until(`document.querySelectorAll('.sound')[${i}].getAttribute('aria-pressed') === 'true'`, 5000);
      await sleep(2500);
      level = -Infinity;
      for (let n = 0; n < 5; ++n) { level = Math.max(level, await peak()); await sleep(100); }
      check(level > -45 && level < -8, `${name} sounds at a safe level (${level} dBFS)`);
    }
    for (const name of ['movement', 'brightness']) {
      await run(`(() => { const s = document.querySelector('#${name}'); Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(s, 0.9); s.dispatchEvent(new Event('input', { bubbles: true })); })()`);
      check(await until(`document.querySelector('#${name}').parentElement.querySelector('output').textContent === '90 %'`), `the ${name} control works`);
    }
    const key = (type) => run(`(() => { const k = document.querySelector('[data-note="62"]'); k.setPointerCapture = () => {}; k.dispatchEvent(new PointerEvent('${type}', { bubbles: true, pointerId: 1 })); })()`);
    await run(`${plugins}.click()`);
    await sleep(500);
    await key('pointerdown');
    check(await until(`${shown}.endsWith('plays D4')`), 'a key plays one note alone');
    await key('pointerup');
    check(await until(`${shown}.includes('silent')`), 'the note ends with the key');
    const pc = async (type, code) => { await call('Input.dispatchKeyEvent', { type, code, key: code.slice(-1).toLowerCase() }); };
    for (const [code, name] of [['KeyQ', 'C3'], ['Digit2', 'C#3'], ['KeyZ', 'C2'], ['KeyS', 'C#2'], ['KeyA', 'A1'], ['BracketRight', 'G4'], ['Slash', 'E3']]) {
      await pc('keyDown', code);
      check(await until(`${shown}.endsWith('plays ${name}')`), `the PC key ${code} plays ${name}`);
      await pc('keyUp', code);
      await until(`${shown}.includes('silent')`);
    }
    await pc('keyDown', 'KeyQ');
    await pc('keyDown', 'Comma');
    await pc('keyUp', 'KeyQ');
    await sleep(400);
    check((await run(shown)).endsWith('plays C3'), 'two keys share C3 until both are up');
    await pc('keyUp', 'Comma');
    await until(`${shown}.includes('silent')`);
    await run(`${plugins}.click()`);
    await sleep(500);
    await run(`${plugins}.click()`);
    await sleep(1500);
    check((await chordNotes()).length >= 4, 'Start plays the chord again after a key started the sound');
    await run(`${plugins}.click()`);
    await sleep(800);
    await pc('keyDown', 'KeyQ');
    await pc('keyDown', 'PageUp');
    await until(`document.querySelector('#octave').textContent === '+1'`);
    await pc('keyUp', 'KeyQ');
    check(await until(`${shown}.includes('silent')`), 'an octave change leaves no stuck note');
    await pc('keyDown', 'KeyQ');
    check(await until(`${shown}.endsWith('plays C4')`), 'Page Up moves the keys up one octave');
    await run(`window.dispatchEvent(new Event('blur'))`);
    check(await until(`${shown}.includes('silent')`), 'leaving the window ends the notes');
    const oneNote = `[...document.querySelectorAll('.mood')].find((b) => b.textContent === 'One note')`;
    await run(`${oneNote}.click()`);
    check(await until(`${oneNote}.getAttribute('aria-pressed') === 'true'`), 'the one-note mode works');
    await run(`document.querySelector('.sound').click()`);
    await sleep(2500);
    check((await chordNotes()).length >= 4, 'a sound leaves the one-note mode and plays the chord');
    const before = (await chordNotes())[0];
    await run(`document.querySelector('#next-chord').click()`);
    check(await until(`${shown}.split(' plays ')[1]?.trim().split(/\\s+/)[0] !== '${before}'`), 'Next chord moves the bass');
    await run(`document.querySelector('#panic').click()`);
    await sleep(1500);
    await peak();
    await run(`${plugins}.click()`);
    check(await until(`${plugins}.textContent.startsWith('Stop')`), 'the plugins start again after Panic');
    await sleep(1000);
    await run(`${plugins}.click()`);
    await sleep(500);
    await peak();
    check((await peak()) === -Infinity, 'the plugins stop');
    await run(`document.querySelectorAll('.rack button:last-of-type').forEach((b) => b.click())`);
    check(await until(`document.querySelector('#slot-instrument').textContent === 'Empty'`), 'the plugins can be removed');
  }
  socket.close();
} catch (error) {
  check(false, error.message);
} finally {
  app.kill();
  await sleep(300);
  console.log(readFileSync(join(data, 'logs/moodfield.log'), 'utf8').trim());
}
process.exit(failed ? 1 : 0);
