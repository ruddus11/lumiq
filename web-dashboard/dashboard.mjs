import { fetchFeeds } from './feeds.mjs';

const $ = (id) => document.getElementById(id);
const date = new Intl.DateTimeFormat('ko-KR', {month:'2-digit', day:'2-digit',
  hour:'2-digit', minute:'2-digit', second:'2-digit', hourCycle:'h23'});
const POLL_MS = 5000;
let active = null;

function status(text, error = false) {
  $('status').textContent = text;
  $('status').dataset.error = String(error);
}
function uploadLabel(time) {
  const seconds = Math.max(0, Math.floor((Date.now() - time) / 1000));
  const age = seconds < 60 ? seconds + '초 전' : Math.floor(seconds / 60) + '분 전';
  return date.format(time) + ' (' + age + ')';
}
function render(rows) {
  const latest = rows[0];
  for (let n = 1; n <= 3; n++) $('stage' + n).textContent = latest?.counts[n-1] ?? '–';
  $('total').textContent = latest?.total ?? '–';
  $('round').textContent = latest?.round ?? '–';
  $('uploaded').textContent = latest ? uploadLabel(latest.time) : '–';
  const trs = rows.map(({ time, counts, total }) => {
    const tr = document.createElement('tr');
    for (const value of [date.format(time), ...counts, total]) {
      const td = document.createElement('td');
      td.textContent = value;
      tr.append(td);
    }
    return tr;
  });
  $('history').replaceChildren(...trs);
}
function stop() {
  if (active) {
    active.controller?.abort();
    clearTimeout(active.timer);
    active = null;
  }
  $('disconnect').disabled = true;
  render([]);
}
async function poll(connection) {
  const controller = new AbortController();
  connection.controller = controller;
  const deadline = setTimeout(() => controller.abort(), 9000);
  try {
    const rows = await fetchFeeds(connection.channel, connection.key, controller.signal);
    if (active !== connection) return;
    render(rows);
    status(rows.length ? 'ThingSpeak 연결됨' : 'ThingSpeak 연결됨 · 아직 응답 기록이 없어요.');
  } catch (error) {
    if (active !== connection) return;
    const message = error instanceof TypeError || error.name === 'AbortError' || error instanceof SyntaxError
      ? 'ThingSpeak에 연결하지 못했어요. 인터넷을 확인해 주세요.' : error.message;
    status(message + ' 마지막으로 받은 값이 있으면 그대로 표시해요.', true);
  } finally {
    clearTimeout(deadline);
    if (active === connection) connection.timer = setTimeout(() => poll(connection), POLL_MS);
  }
}
$('connect').addEventListener('submit', (event) => {
  event.preventDefault();
  const form = event.currentTarget;
  stop();
  active = { channel: form.elements.channel.value.trim(), key: form.elements.key.value.trim() };
  form.elements.key.value = '';
  $('disconnect').disabled = false;
  status('ThingSpeak 읽는 중…');
  poll(active);
});
$('disconnect').addEventListener('click', () => { stop(); status('연결을 해제했어요.'); });
