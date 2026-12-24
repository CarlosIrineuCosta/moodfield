// Drives the real app through its screen in test mode. No sound reaches the output.
// The app runs on a hidden desktop, so it shows no window and never takes the keyboard.
// Usage: node scripts/app-test.mjs <part of the device name> [seconds] [screenshot.png] [basics|play|sounds|tracks]
// Without a part it runs all of them. They run together, except on an ASIO device, which only one app can use.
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
  const parts = ['basics', 'play', 'sounds', 'tracks'];
  const codes = [];
  if (/asio/i.test(device)) for (const name of parts) codes.push(await start(name));
  else codes.push(...await Promise.all(parts.map(start)));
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

const port = 9333 + ['basics', 'play', 'sounds', 'tracks'].indexOf(part);
const launch = () => spawn(join(root, 'build/app/moodfield_artefacts/Release/Moodfield.exe'), ['--test-mode', '--inject-midi', '--hidden-desktop'], {
  cwd: data,
  env: {
    ...process.env,
    MOODFIELD_DATA_DIR: data,
    MOODFIELD_VST3_DIRS: (basics ? [fakes, ...real] : real).join(';'),
    MOODFIELD_SCAN_LIMIT_SECONDS: '15',
    WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: `--remote-debugging-port=${port}`,
  },
});
let app = launch();
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
let failed = false;
const check = (ok, what) => { console.log(`${ok ? 'ok    ' : 'FAILED'} ${what}`); failed ||= !ok; };

try {
  let id = 0;
  let socket;
  const waiting = new Map();
  const requests = [];
  const connect = async () => {
    let page;
    for (let i = 0; i < 60 && !page; ++i) {
      await sleep(250);
      const pages = await fetch(`http://127.0.0.1:${port}/json`).then((r) => r.json()).catch(() => []);
      page = pages.find((p) => p.type === 'page' && p.title === 'Moodfield');
    }
    if (!page) throw new Error('The screen did not open');
    socket = new WebSocket(page.webSocketDebuggerUrl);
    await new Promise((resolve, reject) => { socket.onopen = resolve; socket.onerror = reject; });
    socket.onmessage = ({ data: text }) => {
      const message = JSON.parse(text);
      if (message.method === 'Network.requestWillBeSent') requests.push(message.params.request.url);
      waiting.get(message.id)?.(message.result);
    };
  };
  // Ends the app without a goodbye, as a crash does, and starts it again.
  const restart = async (how) => {
    const ended = once(app, 'exit');
    if (how) await Promise.race([ended, run(`window.__JUCE__.backend.emitEvent('command', { name: 'testEnd', how: '${how}' })`)]);
    else app.kill();
    await ended;
    socket.close();
    await sleep(1500);
    app = launch();
    await connect();
  };
  await connect();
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
  const openTab = (name) => run(`document.querySelector('#tab-${name}').dispatchEvent(new MouseEvent('mousedown', { bubbles: true, button: 0 }))`);
  // Opens a menu and chooses the first line with this text.
  const choose = async (selector, text) => {
    await run(`document.querySelector('${selector}').click()`);
    const items = `[...document.querySelectorAll('.menu-item')]`;
    await until(`${items}.length > 0`);
    const found = await run(`(() => {
      const item = ${items}.find((o) => o.textContent.toLowerCase().includes(${JSON.stringify(text.toLowerCase())}));
      const result = item?.textContent ?? 'not found in: ' + ${items}.map((o) => o.textContent).join(' | ');
      item?.click();
      return result;
    })()`);
    await until(`!document.querySelector('.menu')`);
    return found;
  };
  const picture = async (name) => {
    if (!shot) return;
    await run('scrollTo(0, 0)');
    await sleep(200);
    writeFileSync(shot.replace('.png', `-${name}.png`), Buffer.from((await call('Page.captureScreenshot', { captureBeyondViewport: true, clip: { x: 0, y: 0, width: await run('innerWidth'), height: await run('document.documentElement.scrollHeight'), scale: 1 } })).data, 'base64'));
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
  check(await until(`!!document.querySelector('#tab-setup')`), 'the screen shows the controls');
  await openTab('setup');
  await until(`!!${button}`);
  check(await run(`${button}.disabled`), 'the button is disabled before a device is chosen');

  check(await until(`document.querySelector('.messages li')?.textContent.includes('Note on')`), 'the MIDI monitor shows the latest message first');
  check(await run(`document.querySelectorAll('.messages li')[1].textContent.includes('CC 7 = 64, channel 1')`), 'the MIDI monitor shows a CC message');
  console.log(`       MIDI ports: ${await run(`[...document.querySelectorAll('.ports li')].map((li) => li.textContent).join(' | ')`)}`);

  const chosen = await choose('#device', device);
  console.log(`       device: ${chosen}`);
  check(await until(`!${button}.disabled`, 8000), 'the device opens');
  console.log(`       format: ${await run(`['#rate', '#buffer'].map((s) => document.querySelector(s).textContent).join(', ')`)}`);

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
  await setVolume(-40);
  await sleep(500);
  check((await peak()) === -Infinity, 'the lowest volume is silent');
  await setVolume(10);
  await sleep(500);
  level = await peak();
  check(Math.abs(level + 26) < 0.5, `+10 dB makes the tone 10 dB louder (${level})`);
  await setVolume(-10);

  // The controller. The test port takes the place of the BCR2000, and no real device gets a message.
  await run(`window.__controls = null; window.__JUCE__.backend.addEventListener('controls', (s) => { window.__controls = s; })`);
  const cc = (number, value) => run(`window.__JUCE__.backend.emitEvent('command', { name: 'testMidi', number: ${number}, value: ${value} })`);
  await openTab('controller');
  const learnText = `document.querySelector('#learn-status').textContent`;
  await run(`document.querySelector('#learn-all').click()`);
  check(await until(`${learnText} === 'Turn the knob for Level: Track 1'`), 'the set-up asks for the first knob');
  for (let i = 0; i < 8; ++i) { await cc(1 + i, 64); await cc(1 + i, 65); await sleep(60); }
  check(await until(`${learnText} === 'Press the button for Mute: Track 1'`), 'eight knobs are linked');
  for (let i = 0; i < 12; ++i) { await cc(65 + i, 127); if (i >= 8) await cc(65 + i, 0); await sleep(60); }
  check(await until(`${learnText} === 'Turn the knob for Brightness: Track 1'`), 'twelve buttons are linked');
  for (let i = 0; i < 15; ++i) { await cc(81 + i, 64); await sleep(60); }
  check(await until(`${learnText} === 'Turn the knob for Density: Track 1'`), 'the set-up asks for the new controls');
  await run(`document.querySelector('#stop-learn').click()`);
  check(await until(`${learnText} === '35 of 43 controls are linked'`), 'the set-up can stop early');
  await run(`document.querySelector('#learn-rest').click()`);
  check(await until(`${learnText} === 'Turn the knob for Density: Track 1'`), 'the set-up continues at the first new control');
  for (let i = 0; i < 8; ++i) { await cc(97 + i, 64); await sleep(60); }
  check(await until(`${learnText} === '43 of 43 controls are linked'`), 'all controls are linked');
  await sleep(700);
  await cc(1, 127);
  await cc(81, 0);
  check(await until(`document.querySelectorAll('.strip')[0].querySelector('output').textContent === '+6.0 dB' && document.querySelector('#brightness-0').value === '0'`), 'the knobs move Level and Brightness');
  check(await run(`document.querySelector('#last-moved').textContent`) === 'Controller: Brightness Track 10 %', 'the top shows the knob that moved');
  check(await run(`document.querySelector('[data-control="level1"] i').style.width === '100%' && document.querySelector('[data-control="brightness1"] output').textContent === '0 %'`), 'the lit bars follow the knobs');
  await picture('controller');
  await cc(65, 0);
  check(await until(`document.querySelectorAll('.track-mute')[0].getAttribute('aria-pressed') === 'true'`), 'a button mutes track 1');
  await cc(65, 127);
  check(await until(`document.querySelectorAll('.track-mute')[0].getAttribute('aria-pressed') === 'false'`), 'the same button opens track 1');
  await cc(85, 127);
  check(await until(`document.querySelector('#volume').value === '10'`), 'a knob moves the master volume');
  await cc(85, 76);
  await cc(87, 95);
  check(await until(`document.querySelectorAll('.moods button')[3].dataset.state === 'on'`), 'a knob chooses the mood');
  await sleep(600);
  await run(`document.querySelectorAll('.track-solo')[1].click()`);
  check(await until(`window.__controls?.sent.includes('CC 70 = 127, channel 2')`), 'a change on the screen goes back to the controller');
  await run(`document.querySelectorAll('.track-solo')[1].click()`);
  check(await until(`document.querySelectorAll('.track-solo')[1].getAttribute('aria-pressed') === 'false'`), 'Solo goes off again');
  check(JSON.parse(readFileSync(join(data, 'controls.json'), 'utf8')).length === 43, 'the links are saved');
  await setVolume(-10);

  await call('Page.reload');
  await sleep(1500);
  await openTab('setup');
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
  await run(`document.querySelectorAll('.moods button')[3].click()`);
  check(await until(`document.querySelectorAll('.moods button')[3].dataset.state === 'on'`), 'the mood changes');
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
  check(await until(`document.querySelector('#speed').parentElement.querySelector('output').textContent === '8x'`), 'the speed control works');
  await sleep(1000);
  await run(`document.querySelector('#panic').click()`);
  await sleep(300);
  check((await peak()) === -Infinity, 'Panic silences the drone and its reverb');
  await run(`${drone}.click()`);
  check(await until(`${drone}.textContent.startsWith('Stop')`), 'the drone can start after Panic');

  for (const skin of ['Gray', 'Sand', 'Charcoal']) {
    await run(`[...document.querySelectorAll('.skins button')].find((b) => b.textContent === '${skin}').click()`);
    await sleep(200);
    check(await run(`document.documentElement.dataset.skin`) === skin.toLowerCase(), `the ${skin} colours work`);
    await openTab('play');
    await picture(skin.toLowerCase());
  }
  await openTab('setup');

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
    const load = async (slot, name) => {
      await run(`document.querySelector('#${slot}').click()`);
      const item = `document.querySelector('[data-plugin="${name}"]')`;
      await until(`!!document.querySelector('.groups')`);
      await run(`document.querySelector('.groups button').click()`);
      await until(`!!${item}`);
      await run(`${item}.click()`);
    };
    const inSlot = (slot, name) => `document.querySelector('#${slot} strong').textContent === '${name}'`;
    check(await run(`${plugins}.disabled`), 'the plugins cannot start before an instrument is loaded');
    await openTab('sounds');
    check(await until(`!!document.querySelector('.sound')`), 'the sounds appear after the scan');
    await run(`document.querySelector('.sound').click()`);
    check(await until(inSlot('slot-0-0', 'Surge XT'), 30000), 'a sound loads its synth');
    check(await until(`${plugins}.textContent.startsWith('Stop')`), 'the sound plays at once');
    await run(`${plugins}.click()`);
    await sleep(500);
    await load('slot-0-1', 'Surge XT Effects');
    check(await until(inSlot('slot-0-1', 'Surge XT Effects'), 30000), 'the effect loads');
    await run(`document.querySelectorAll('.open-window:not(:disabled)').forEach((b) => b.click())`);
    await sleep(4000);
    await run(`${plugins}.click()`);
    level = -Infinity;
    for (let i = 0; i < 200 && level <= -60; ++i) { await sleep(100); level = Math.max(level, await peak()); }
    check(level > -60, `the plugins make sound (${level} dBFS)`);
    const setSearch = (selector, value) => run(`(() => { const s = document.querySelector('${selector}'); Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(s, '${value}'); s.dispatchEvent(new Event('input', { bubbles: true })); })()`);
    const notesOf = (track) => `document.querySelectorAll('.strip')[${track}].querySelector('.sounding').textContent`;
    const shown = `document.querySelector('#sounding').textContent`;
    const names12 = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'];
    const setFader = (id, value) => run(`(() => { const s = document.querySelector('#${id}'); Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(s, ${value}); s.dispatchEvent(new Event('input', { bubbles: true })); s.dispatchEvent(new FocusEvent('focusout', { bubbles: true })); })()`);
    const chordNotes = async () => ((await run(shown)).split(' plays ')[1] ?? '').split(/\s+/).filter(Boolean);
    if (part === 'play') {
    const moodButton = (i) => `document.querySelectorAll('.moods button')[${i}]`;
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
    }
    if (part === 'sounds') {
    const names = await run(`[...document.querySelectorAll('.sound')].map((b) => b.textContent)`);
    for (const [i, name] of names.entries()) {
      await run(`document.querySelectorAll('.sound')[${i}].click()`);
      await until(`document.querySelectorAll('.sound')[${i}].getAttribute('aria-pressed') === 'true'`, 5000);
      await sleep(2500);
      level = -Infinity;
      for (let n = 0; n < 5; ++n) { level = Math.max(level, await peak()); await sleep(100); }
      check(level > -45 && level < -8, `${name} sounds at a safe level (${level} dBFS)`);
    }
    const banks = await run(`[...document.querySelectorAll('.bank')].map((b) => b.textContent)`);
    check(banks.length > 10, `the sounds are in banks (${banks.join(', ')})`);
    const pressed = `document.querySelector('.sound[aria-pressed="true"]')?.textContent`;
    for (const bank of ['Pads', 'Bells', 'Keys and organs', 'Basses', 'Drums and percussion', 'Leads']) {
      await run(`[...document.querySelectorAll('.bank')].find((b) => b.textContent.startsWith('${bank}')).click()`);
      await sleep(200);
      for (let n = 0; n < 2; ++n) {
        const old = await run(pressed);
        const begin = Date.now();
        await run(`document.querySelector('#next-sound').click()`);
        const changed = await until(`!document.querySelector('#loading') && !!${pressed} && ${pressed} !== ${JSON.stringify(old ?? '')}`, 10000);
        const took = Date.now() - begin;
        await sleep(1200);
        level = -Infinity;
        for (let k = 0; k < 12; ++k) { level = Math.max(level, await peak()); await sleep(100); }
        check(changed && level < -4, `Next in ${bank}: ${await run(pressed)} (${level} dBFS, ${took} ms)`);
      }
    }
    await setSearch('#sound-search', 'cryst');
    check(await until(`[...document.querySelectorAll('.sound')].some((b) => b.textContent === 'Crystals')`), 'part of a name finds a sound');
    await run(`document.querySelector('.bank').click()`);
    await sleep(200);
    await run(`document.querySelector('.sound').click()`);
    await until(`!document.querySelector('#loading') && ${pressed} === 'Fade To Black'`, 10000);
    for (const name of ['movement', 'brightness']) {
      await run(`(() => { const s = document.querySelector('#${name}-0'); Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(s, 0.9); s.dispatchEvent(new Event('input', { bubbles: true })); })()`);
      check(await until(`document.querySelector('#${name}-0').parentElement.querySelector('output').textContent === '90 %'`), `the ${name} control works`);
    }
    check((await run(`document.querySelector('#dropouts').textContent`)) === '0', `no dropout while the sounds change (${await run(`document.querySelector('#dropouts').textContent`)})`);
    }
    if (part === 'play') {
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
    check(await run(`${plugins}.textContent.startsWith('Start')`), 'Start stays available while only keys play');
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
    await run(`${plugins}.click()`);
    // An old note can still overlap a new one.
    for (const [density, least, most] of [[0, 1, 1], [0.34, 3, 3], [1, 5, 8]]) {
      await setFader('density-0', density);
      await sleep(1500);
      const count = (await chordNotes()).length;
      check(count >= least && count <= most, `density ${density * 100} % plays ${count} notes of the chord`);
    }
    await setFader('density-0', 0.5);
    await run(`${plugins}.click()`);
    await sleep(800);
    await choose('#notes-0', 'Single');
    check(await until(`!document.querySelector('#length-0').disabled`), 'single notes have a length');
    await run(`${plugins}.click()`);
    let most = 0;
    for (let i = 0; i < 60; ++i) { most = Math.max(most, (await chordNotes()).length); await sleep(100); }
    check(most === 1, `single notes come one at a time (${most})`);
    await run(`${plugins}.click()`);
    await sleep(800);
    await choose('#notes-0', 'One held');
    await pc('keyDown', 'KeyC');
    await pc('keyUp', 'KeyC');
    await sleep(300);
    check(await run(`document.querySelector('#notes-0').textContent`) === 'One held note', `a piano key does not change the menu (${await run(`document.querySelector('#notes-0').textContent`)})`);
    await run(`${plugins}.click()`);
    check(await until(`${shown}.endsWith('plays D2')`), 'the one-note mode works');
    await openTab('sounds');
    await until(`!!document.querySelector('.sound')`);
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

    }
    if (part === 'tracks') {
    // Three tracks play together. The sound must not stop while a synth loads.
    const pick = (track) => run(`document.querySelectorAll('.strip .pick')[${track}].click()`);
    const loaded = `!document.querySelector('#loading') && ${[0, 1, 2].map((t) => `(document.querySelectorAll('.strip')[${t}].className === 'strip' || ${inSlot(`slot-${t}-0`, 'Surge XT')})`).join(' && ')}`;
    for (const [track, sound] of [[1, 'Basic Pad'], [2, 'Crystals']]) {
      await pick(track);
      await sleep(200);
      await run(`[...document.querySelectorAll('.sound')].find((b) => b.textContent === '${sound}').click()`);
      check(await until(loaded, 30000), `${sound} loads on track ${track + 1}`);
    }
    const stripPeak = (track) => run(`document.querySelectorAll('.strip .meter div')[${track}].style.transform`).then((t) => parseFloat(t.slice(7)));
    const loudest = async (track, times = 60) => { let top = 0; for (let i = 0; i < times; ++i) { top = Math.max(top, await stripPeak(track)); await sleep(100); } return top; };
    const sizes = [0, 0, 0, 0];
    for (let i = 0; i < 50; ++i) {
      for (let track = 0; track < 4; ++track) {
        const text = await run(notesOf(track));
        sizes[track] = Math.max(sizes[track], text === 'Silent' ? 0 : text.split(' ').length);
      }
      await sleep(100);
    }
    check(sizes[0] >= 4 && sizes[1] >= 1 && sizes[1] <= 2 && sizes[2] >= 1 && sizes[3] === 0, `chord, bass and melody play together (${sizes.join(', ')} notes)`);
    const levels = await Promise.all([0, 1, 2].map((track) => loudest(track)));
    check(levels.every((x) => x > 0.05), `three tracks make sound (${levels.map((x) => x.toFixed(2)).join(', ')})`);
    await picture('sounds');
    await openTab('play');
    await picture('tracks');
    await run(`document.querySelector('#slot-1-3').click()`);
    await until(`!!document.querySelector('.groups')`);
    await picture('menu');
    await run(`document.querySelector('#slot-1-3').click()`);
    await until(`!document.querySelector('.menu')`);
    const press = (kind, track) => run(`document.querySelectorAll('.track-${kind}')[${track}].click()`);
    await press('solo', 1);
    await sleep(600);
    check((await loudest(0, 10)) === 0 && (await loudest(1, 20)) > 0.05, 'Solo leaves one track');
    await press('solo', 1);
    await press('mute', 0);
    await sleep(600);
    check((await loudest(0, 10)) === 0, 'Mute silences one track');
    await press('mute', 0);
    console.log(`       three synths: load ${await run(`document.querySelectorAll('dd')[2].textContent`)}, dropouts ${await run(`document.querySelector('#dropouts').textContent`)}`);
    check((await run(`document.querySelector('#dropouts').textContent`)) === '0', 'no dropout with three synths');

    // The meter, a master effect and the reverb slot.
    check(await run(`/^-?[0-9.]+ dB$/.test(document.querySelector('#mix-peak').textContent)`), `the meter shows the mix (${await run(`document.querySelector('#mix-peak').textContent`)})`);
    await load('master-1', 'Surge XT Effects');
    check(await until(inSlot('master-1', 'Surge XT Effects'), 30000), 'a master effect loads');
    await load('slot-2-3', 'Surge XT Effects');
    check(await until(inSlot('slot-2-3', 'Surge XT Effects'), 30000), 'an effect loads in the reverb slot');
    await until(`!document.querySelector('#loading') && !document.querySelector('.menu')`);
    await setFader('space-2', 0.7);
    check(await until(`document.querySelector('#space-2').parentElement.querySelector('output').textContent === '70 %'`), 'Space works with a reverb');
    await sleep(700);
    check(await run(`document.querySelector('#space-2').value === '0.7'`), 'Space stays where the player leaves it');
    await run(`document.querySelector('#slot-2-3').click()`);
    await until(`!!document.querySelector('.space-link')`);
    console.log(`       ${await run(`document.querySelector('.space-link').textContent`)}`);
    await run(`document.querySelector('.learn-space').click()`);
    check(await until(`document.querySelector('.space-link').textContent.includes('move the control')`), 'Learn Space waits for a control');
    await run(`document.querySelector('.learn-space').click()`);
    check(await until(`!document.querySelector('.space-link').textContent.includes('move the control')`), 'Learn Space can stop');
    check((await loudest(0)) > 0.05, 'the tracks still play through the master effect');

    const listed = `document.querySelectorAll('.found button').length`;
    check(await run(`document.querySelectorAll('.groups button').length`) === 2 && await run(listed) === 1, 'the menu of an effect shows categories and no instrument');
    await setSearch('.plugin-search', 'nothing');
    check(await until(`${listed} === 0`), 'the search hides other plugins');
    await setSearch('.plugin-search', 'eff');
    check(await until(`${listed} === 1`), 'part of a word finds a plugin');
    await call('Input.dispatchKeyEvent', { type: 'keyDown', key: 'Escape', code: 'Escape', windowsVirtualKeyCode: 27 });
    check(await until(`!document.querySelector('.menu')`) && await run(`document.querySelector('#mute').textContent`) === 'Mute', 'Escape closes a menu and does not mute');

    // Save, change everything, open, and save again. Both files must be equal.
    const setPan = (track, value) => run(`(() => {
      const s = document.querySelectorAll('.strip')[${track}].querySelectorAll('input')[1];
      Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(s, ${value});
      s.dispatchEvent(new Event('input', { bubbles: true }));
      s.dispatchEvent(new FocusEvent('focusout', { bubbles: true }));
    })()`);
    const panOf = (track) => `document.querySelectorAll('.strip')[${track}].querySelectorAll('output')[1].textContent`;
    const save = async (name) => {
      await run(`(() => { const s = document.querySelector('#session-name'); Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(s, '${name}'); s.dispatchEvent(new Event('input', { bubbles: true })); })()`);
      await sleep(200);
      await run(`document.querySelector('#save-session').click()`);
      return until(`document.querySelector('#save-session').textContent === 'Save again' && document.querySelector('#session-name').value === '${name}'`, 8000);
    };
    const read = (name) => JSON.parse(readFileSync(join(data, 'sessions', `${name}.json`), 'utf8'));
    const names3 = `[...document.querySelectorAll('.strip .pick span')].map((x) => x.textContent).join('|')`;
    await setPan(1, -0.5);
    await until(`${panOf(1)} === '50 L'`);
    check(await save('Test A'), 'a session can be saved');
    await setPan(1, 0.5);
    await pick(2);
    await openTab('sounds');
    await sleep(200);
    await run(`[...document.querySelectorAll('.sound')].find((b) => b.textContent === 'Drone Music').click()`);
    await until(`${names3}.includes('Drone Music')`, 10000);
    await pick(0);
    await sleep(200);
    await run(`document.querySelector('#slot-0-1').click()`);
    await until(`!!document.querySelector('.slot-remove')`);
    await run(`document.querySelector('.slot-remove').click()`);
    check(await until(inSlot('slot-0-1', 'Empty')), 'an effect can be removed');
    await choose('#open-session', 'Test A');
    await sleep(500);
    check(await until(`!document.querySelector('#loading') && ${names3} === 'Fade To Black|Basic Pad|Crystals|Empty' && ${panOf(1)} === '50 L' && ${inSlot('slot-0-1', 'Surge XT Effects')}`, 40000),
      `the session comes back (${await run(names3)}, ${await run(panOf(1))})`);
    await sleep(500);
    await save('Test B');
    const [a, b] = [read('Test A'), read('Test B')];
    check(a.master[1]?.name === 'Surge XT Effects' && b.master[1]?.name === 'Surge XT Effects' && b.tracks[2].slots[3]?.name === 'Surge XT Effects', 'the master effect and the reverb are in the session');
    // Two things may differ: the date of the scan, and the size of a synth window that was open.
    for (const s of [a, b]) {
      for (const slot of [...s.tracks.flatMap((t) => t.slots), ...s.master].filter(Boolean)) slot.plugin = slot.plugin.replace(/infoUpdateTime="\w+"/, '');
      delete s.tracks[0].slots[0].state;
    }
    const differ = a.tracks.flatMap((t, i) => Object.keys(t).filter((k) => JSON.stringify(t[k]) !== JSON.stringify(b.tracks[i][k])).map((k) => `track ${i + 1} ${k}`));
    check(differ.length === 0 && a.speed === b.speed && a.mood === b.mood, `the plugins get exactly the same settings back (${differ.join(', ') || 'no difference'})`);

    check((await run(`document.querySelector('#dropouts').textContent`)) === '0', `no dropout while a session opens (${await run(`document.querySelector('#dropouts').textContent`)})`);

    // A session from before the reverb slot and the master.
    const old = read('Test A');
    delete old.master;
    for (const track of old.tracks) { track.slots.length = 3; delete track.density; delete track.length; }
    old.tracks[1].slots[2] = { ...old.tracks[0].slots[1], plugin: old.tracks[0].slots[1].plugin.replace(/category="[^"]*"/, 'category="Fx|Reverb"') };
    writeFileSync(join(data, 'sessions', 'Old.json'), JSON.stringify(old));
    await run(`window.__JUCE__.backend.emitEvent('command', { name: 'openSession', session: 'Old' })`);
    await sleep(500);
    await pick(1);
    check(await until(`!document.querySelector('#loading') && ${inSlot('slot-1-3', 'Surge XT Effects')} && ${inSlot('slot-1-2', 'Empty')} && ${inSlot('master-1', 'Empty')}`, 40000), 'an older session opens, and its reverb moves to the reverb slot');
    await pick(0);

    await restart();
    check(await until(`!!document.querySelector('.strip') && !document.querySelector('#loading') && ${names3} === 'Fade To Black|Basic Pad|Crystals|Empty' && ${panOf(1)} === '50 L'`, 40000), 'the session comes back after a restart');
    check(await run(`${plugins}.textContent.startsWith('Start')`), 'nothing plays by itself after a restart');
    await openTab('setup');
    check(await until(`!!${button} && !${button}.disabled`, 8000), 'the device opens again');
    await setVolume(-10);
    await run(`${plugins}.click()`);
    check((await loudest(0)) > 0.05, 'the session plays after a restart');

    writeFileSync(join(data, 'session-loading.txt'), 'Surge XT');
    await restart();
    check(await until(`document.querySelector('.error')?.textContent.includes('Recovered')`, 15000), 'after a crash during loading, the session waits under a new name');
    await until(`!!document.querySelector('.strip')`);
    await sleep(1000);
    check((await run(names3)) === 'Empty|Empty|Empty|Empty', `the app does not load that plugin again by itself (${await run(names3)})`);
    }
  }
  if (basics) {
    const log = () => readFileSync(join(data, 'logs/moodfield.log'), 'utf8');
    for (const [how, words] of [['crash', 'It crashed: crash-'], ['exit', 'A module ended it: exit-'], [undefined, 'It left no record']]) {
      await restart(how);
      check(log().trim().split('\n').findLast((line) => line.includes('did not close normally'))?.includes(words), `the log tells why the last run ended (${how ?? 'stopped from outside'})`);
    }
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
