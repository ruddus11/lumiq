import { test } from 'node:test';
import assert from 'node:assert/strict';
import { feedURL, readFeeds, fetchFeeds } from '../feeds.mjs';
const row = (id, round=2, counts=[1,2,0]) => ({
  entry_id:id, created_at:'2026-12-05T11:00:00Z', field1:String(counts[0]),
  field2:String(counts[1]), field3:String(counts[2]), field4:String(counts.reduce((a,b)=>a+b,0)), field5:String(round)
});
test('builds public and private read-only ThingSpeak URLs', () => {
  assert.equal(feedURL('123').href,'https://api.thingspeak.com/channels/123/feeds.json?results=30');
  assert.equal(feedURL('123','TOKEN123').searchParams.get('api_key'),'TOKEN123');
  for (const ch of ['','0','../foo','123?other=1','123/../../update','0123']) assert.throws(()=>feedURL(ch));
  assert.throws(()=>feedURL('123','ABC&x=1'));
});
test('preserves zeros, parses counts, sorts newest and omits older rounds', () => {
  const rows = readFeeds({feeds:[row(10,1),row(11,2,[0,0,0]),row(12)]});
  assert.deepEqual(rows.map(({entry,counts,total})=>[entry,counts,total]),[[12,[1,2,0],3],[11,[0,0,0],0]]);
});
test('empty feed is not a zero count; rejects wrong or incomplete latest sample', () => {
  assert.deepEqual(readFeeds({feeds:[]}),[]);
  assert.throws(()=>readFeeds({feeds:[row(10),{...row(11),field4:'7'}]}));
  assert.throws(()=>readFeeds({feeds:[{...row(11),field1:null}]}));
  assert.throws(()=>readFeeds({feeds:[{...row(11),field5:'0'}]}));
});
test('a new round starts at zero without summing repeated snapshots', () => {
  assert.deepEqual(readFeeds({feeds:[row(1,1),row(2,1),row(3,2,[0,0,0])]}).map(x=>x.total),[0]);
});
test('requests omit cookies and referrers; validates channel id and handles private-channel denials', async () => {
  const stub = async (url, opts) => {
    assert.equal(url.origin,'https://api.thingspeak.com');
    assert.equal(opts.credentials,'omit');
    assert.equal(opts.referrerPolicy,'no-referrer');
    assert.equal(opts.redirect,'error');
    return new Response(JSON.stringify({channel:{id:123},feeds:[row(1)]}));
  };
  assert.equal((await fetchFeeds('123','',undefined,stub))[0].total,3);
  await assert.rejects(()=>fetchFeeds('124','',undefined,stub),/채널 ID/);
  await assert.rejects(()=>fetchFeeds('123','',undefined,()=>new Response('',{status:401})),/Read API Key/);
});
