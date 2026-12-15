'use strict';
const byId = id => document.getElementById(id);
const groups = {
  Vehicles: ['rover', 'skiff', 'sub'],
  Stations: ['observatory', 'greenhouse', 'beacon'],
  'Field tools': ['camera', 'radio', 'compass']
};
const deliveries = Object.fromEntries(Object.entries(groups).map(([name, keys]) => [name, keys.pop()]));
const labels = {rover:'Rover',skiff:'Skiff',sub:'Submersible',observatory:'Observatory',greenhouse:'Greenhouse',beacon:'Beacon',camera:'Camera',radio:'Radio',compass:'Compass'};
const stage = byId('stage');
const inbox = byId('inbox');
const bell = byId('bell');
const pending = new Set();
let current = '', selected = '', turn = 0, audio;
function picture(key) {
  return `<img src="art/${key}.webp" alt="${labels[key]} in the Arctic">`;
}
function button(parent, html, action) {
  const b = document.createElement('button');
  b.innerHTML = html;
  b.onclick = action;
  parent.append(b);
  return b;
}
function toggleInbox(open) {
  inbox.hidden = !open;
  bell.setAttribute('aria-expanded', String(open));
}
function updateInbox() {
  byId('count').textContent = pending.size;
  bell.classList.toggle('pending', pending.size > 0);
  inbox.textContent = pending.size ? '' : 'All caught up. Try Send from agent.';
  for (const group of [...pending].reverse()) {
    const key = deliveries[group];
    button(inbox, picture(key) + 'Open ' + labels[key], () => {
      pending.delete(group);
      updateInbox();
      gallery(group, key);
    });
  }
}
function home() {
  current = selected = '';
  toggleInbox(false);
  stage.className = '';
  stage.replaceChildren();
  for (const [group, keys] of Object.entries(groups)) {
    const b = button(stage, picture(keys[0]) + `<span>${group}<b>${keys.length} previews ›</b></span>`, () => gallery(group, keys[0]));
    b.className = 'cover';
  }
  byId('status').textContent = 'Choose a collection to open Gallery.';
}
function gallery(group, key) {
  current = group;
  selected = key;
  toggleInbox(false);
  stage.className = 'gallery';
  stage.innerHTML = '<aside></aside><figure></figure>';
  const keys = groups[group];
  const index = keys.indexOf(key);
  for (const item of keys) {
    const b = button(stage.firstChild, picture(item) + labels[item], () => gallery(group, item));
    b.setAttribute('aria-pressed', String(item === key));
  }
  stage.lastChild.innerHTML = picture(key) + '<div class="switch"></div>';
  const controls = stage.lastChild.lastChild;
  button(controls, '←', () => step(-1)).ariaLabel = 'Previous preview';
  controls.append(labels[key]);
  button(controls, '→', () => step(1)).ariaLabel = 'Next preview';
  byId('status').textContent = `${group} · ${index+1} of ${keys.length}`;
}
function step(n) {
  const keys = groups[current];
  if(keys) gallery(current, keys[(keys.indexOf(selected)+n+keys.length)%keys.length]);
}
async function chime() {
  if (!byId('sound').checked || !window.AudioContext) return;
  audio ??= new AudioContext();
  await audio.resume();
  for (const [hz, delay] of [[660,0],[990,0.09]]) {
    const t = audio.currentTime + delay;
    const oscillator = audio.createOscillator(), gain = audio.createGain();
    oscillator.frequency.value = hz;
    gain.gain.setValueAtTime(0,t);
    gain.gain.linearRampToValueAtTime(0.055,t+0.009);
    gain.gain.exponentialRampToValueAtTime(0.0001,t+0.34);
    oscillator.connect(gain).connect(audio.destination);
    oscillator.start(t);
    oscillator.stop(t+0.35);
  }
}
byId('send').onclick = () => {
  const names = Object.keys(groups);
  const group = names[turn++ % names.length];
  const key = deliveries[group];
  const revision = groups[group].includes(key);
  if (!revision) {
    groups[group].push(key);
    if (!current) home();
    else if (current === group) gallery(current, selected);
  }
  pending.delete(group);
  pending.add(group);
  updateInbox();
  toggleInbox(true);
  byId('status').textContent = `Agent sent ${revision ? 'a revision' : 'a render'} · ${group} / ${labels[key]}`;
  chime().catch(() => { byId('sound').checked = false; });
};
byId('home').onclick = home;
byId('reset').onclick = () => { turn=0; for (const keys of Object.values(groups)) keys.length=2; pending.clear(); updateInbox(); home(); };
bell.onclick = () => toggleInbox(inbox.hidden);
document.addEventListener('keydown', e => {
  if (e.key === 'Escape') inbox.hidden ? home() : toggleInbox(false);
  if (e.key === 'ArrowLeft') step(-1);
  if (e.key === 'ArrowRight') step(1);
});
updateInbox();
home();
