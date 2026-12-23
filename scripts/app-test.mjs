// Drives the real app through its screen in muted mode. No sound reaches the output.
// Usage: node scripts/app-test.mjs <part of the device name> [seconds] [screenshot.png]
import { spawn } from 'node:child_process';
import { mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const [device, seconds = '20', shot] = process.argv.slice(2);
if (!device) throw new Error('Name an output device');
const root = dirname(dirname(fileURLToPath(import.meta.url)));
const data = join(root, '.cache', 'app-test');
rmSync(data, { recursive: true, force: true });
mkdirSync(data, { recursive: true });

const port = 9333;
const app = spawn(join(root, 'build/app/moodfield_artefacts/Release/Moodfield.exe'), ['--muted', '--inject-midi'], {
  cwd: data,
  env: {
    ...process.env,
    MOODFIELD_DATA_DIR: data,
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

  await run(`${button}.click()`);
  check(await until(`${button}.textContent.startsWith('Stop')`), 'the button starts the tone');
  await sleep(1000);
  const peak = await run(`document.querySelectorAll('dd')[1].textContent`);
  check(Math.abs(parseFloat(peak) + 36) < 0.5, `the level is -36 dBFS (${peak})`);
  if (shot) writeFileSync(shot, Buffer.from((await call('Page.captureScreenshot')).data, 'base64'));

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
  socket.close();
} catch (error) {
  check(false, error.message);
} finally {
  app.kill();
  await sleep(300);
  console.log(readFileSync(join(data, 'logs/moodfield.log'), 'utf8').trim());
}
process.exit(failed ? 1 : 0);
