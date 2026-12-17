import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

// MSFS can create a coui view before its native listener is available.
// Even a stale X-Plane query string must never install the X-Plane adapter there.
const source = new URL(process.argv[2] || '../bridge.js', import.meta.url);
for (const surface of ['main', 'mini']) {
  const timers = [], sent = [];
  const host = vm.createContext({
    location: { protocol: 'coui:', search: '?host=xplane' },
    document: { hidden: false }, console,
    setTimeout: fn => timers.push(fn), setInterval: () => 1, clearInterval() {},
    xplane: { fscs() { assert.fail('An MSFS panel called X-Plane'); } }
  });
  vm.runInContext(readFileSync(source, 'utf8'), host);
  const bridge = host.FSCBridge.create({surface});
  assert.equal(bridge.mode, 'commbus');
  assert.equal(bridge.demo, null);
  assert.equal(host.fscsSetPanelOpen, undefined);
  bridge.start();
  assert.equal(timers.length, 1);
  let ready;
  host.RegisterCommBusListener = onOpen => {
    ready = onOpen;
    return { on() {}, callWasm(channel, data) {
      assert.equal(channel, 'FSCS_UI_TO_HOST');
      sent.push(JSON.parse(data));
    } };
  };
  timers.shift()();
  ready();
  assert.equal(sent[0].action, 'Hello');
  assert.equal(sent[0].payload.surface, surface);
  bridge.stop();
}
console.log('Both MSFS surfaces waited for CommBus and sent their own Hello.');
