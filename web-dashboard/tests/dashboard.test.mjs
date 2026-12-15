import { test } from 'node:test';
import assert from 'node:assert/strict';
test('submitting a channel updates the display; disconnect clears it', async () => {
  class Element {
    constructor() { this.callbacks = {}; this.dataset = {}; this.children = []; }
    addEventListener(name, fn) { this.callbacks[name] = fn; }
    replaceChildren(...nodes) { this.children = nodes; }
    append(node) { this.children.push(node); }
  }
  const nodes = new Map();
  globalThis.document = {
    getElementById(id) { if (!nodes.has(id)) nodes.set(id, new Element()); return nodes.get(id); },
    createElement() { return new Element(); },
  };
  globalThis.fetch = async () => new Response(JSON.stringify({
    channel:{id:123}, feeds:[{created_at:new Date(Date.now() - 120000).toISOString(),entry_id:1,field1:'2',
    field2:'1',field3:'0',field4:'3',field5:'1'}],
  }));
  const retries = [];
  const setTimeoutBefore = globalThis.setTimeout;
  globalThis.setTimeout = (callback, delay, ...args) => {
    retries.push(delay);
    return setTimeoutBefore(callback, delay, ...args);
  };
  await import('../dashboard.mjs');
  const fields = { channel:{value:'123'}, key:{value:'TEST123'} };
  nodes.get('connect').callbacks.submit({preventDefault(){}, currentTarget:{elements:fields}});
  try {
    await new Promise(resolve => setImmediate(resolve));
    assert.equal(fields.key.value,'');
    assert.equal(nodes.get('stage1').textContent,2);
    assert.equal(nodes.get('stage3').textContent,0);
    assert.equal(nodes.get('total').textContent,3);
    assert.equal(nodes.get('history').children.length,1);
    assert.match(nodes.get('status').textContent,/연결됨/);
    assert.equal(nodes.get('status').dataset.error, 'false');
    assert.match(nodes.get('uploaded').textContent, /2분 전/);
    assert.equal(retries.at(-1), 5000);
  } finally {
    nodes.get('disconnect').callbacks.click();
    globalThis.setTimeout = setTimeoutBefore;
  }
  assert.equal(nodes.get('total').textContent,'–');
  assert.equal(nodes.get('history').children.length,0);
});
