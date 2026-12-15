const int = (value, min = 0) => {
  if (!['string', 'number'].includes(typeof value) || !/^\d+$/.test(String(value))) return null;
  const n = Number(value);
  return Number.isSafeInteger(n) && n >= min ? n : null;
};

export function feedURL(channel, key = '') {
  if (!/^[1-9][0-9]{0,11}$/.test(channel) || (key && !/^[A-Za-z0-9]{1,64}$/.test(key))) {
    throw new Error('채널 ID 또는 Read API Key 형식을 확인해 주세요.');
  }
  const url = new URL(`https://api.thingspeak.com/channels/${channel}/feeds.json`);
  url.searchParams.set('results', '30');
  if (key) url.searchParams.set('api_key', key);
  return url;
}

export function readFeeds(payload) {
  if (!Array.isArray(payload?.feeds)) throw new Error('ThingSpeak 응답을 읽을 수 없어요.');
  if (!payload.feeds.length) return [];
  const parsed = payload.feeds.map((f) => {
    const counts = [int(f?.field1), int(f?.field2), int(f?.field3)];
    const total = int(f?.field4), round = int(f?.field5, 1);
    const entry = int(f?.entry_id, 1), time = Date.parse(f?.created_at);
    if (counts.includes(null) || total === null || total !== counts.reduce((a, b) => a + b, 0) ||
        round === null || entry === null || !Number.isFinite(time)) return null;
    return { counts, total, round, entry, time };
  }).filter(Boolean).sort((a,b) => b.entry - a.entry);
  if (!parsed.length || parsed[0].entry !== int(payload.feeds.at(-1)?.entry_id, 1)) {
    throw new Error('최신 기록의 Field 1~5가 루미Q 형식과 달라요.');
  }
  const latest = parsed[0];
  const rows = [], seen = new Set();
  for (const row of parsed) {
    if (row.round !== latest.round) break;
    if (!seen.has(row.entry)) rows.push(row);
    seen.add(row.entry);
  }
  return rows;
}

export async function fetchFeeds(channel, key, signal, fetcher = fetch) {
  const response = await fetcher(feedURL(channel, key), {
    signal, cache: 'no-store', credentials: 'omit', referrerPolicy: 'no-referrer', redirect: 'error',
  });
  if ([401, 403, 404].includes(response.status)) {
    throw new Error('채널을 읽을 수 없어요. 채널 ID와 비공개 채널의 Read API Key를 확인해 주세요.');
  }
  if (!response.ok) throw new Error('ThingSpeak 응답 오류. 잠시 후 다시 시도해요.');
  const data = await response.json();
  if (data === -1 || data === '-1') throw new Error('비공개 채널의 Read API Key를 확인해 주세요.');
  if (String(data?.channel?.id) !== channel) throw new Error('채널 ID를 확인해 주세요.');
  return readFeeds(data);
}
