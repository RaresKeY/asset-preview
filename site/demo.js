const $ = selector => document.querySelector(selector);
const icons = {
  sidebar: 'M5 4H19Q21 4 21 6V18Q21 20 19 20H5Q3 20 3 18V6Q3 4 5 4ZM9 4V20',
  gallery: 'M5 4H19Q21 4 21 6V18Q21 20 19 20H5Q3 20 3 18V6Q3 4 5 4ZM10 4V20M3 12H10',
  single: 'M5 4H19Q21 4 21 6V18Q21 20 19 20H5Q3 20 3 18V6Q3 4 5 4Z',
  grid: 'M3 3H10V10H3ZM14 3H21V10H14ZM3 14H10V21H3ZM14 14H21V21H14Z',
  folder: 'M3 5H10L13 8H21V19H3ZM3 11H21',
  left: 'M15 5L8 12L15 19', right: 'M9 5L16 12L9 19', down: 'M7 10L12 14L17 10',
  search: 'M17 10A7 7 0 1 1 3 10A7 7 0 1 1 17 10M15 15L22 22',
  bell: 'M3 18Q6 15 6 10C6 1 18 1 18 10Q18 15 21 18ZM10 21H14',
  menu: 'M3 5H21M3 12H21M3 19H21', plus: 'M4 12H20M12 4V20', minus: 'M4 12H20',
  tray: 'M3 14L6 6H18L21 14V19H3ZM3 14H9L10 16H14L15 14H21',
  spark: 'M10 3L12 10L19 12L12 14L10 21L8 14L1 12L8 10ZM19 2V8M16 5H22',
  full: 'M3 9V4H8M16 4H21V9M21 15V20H16M8 20H3V15',
  more: 'M4 12H5M11.5 12H12.5M19 12H20', check: 'M4 12L10 18L20 6',
  sun: 'M17 12A5 5 0 1 0 7 12A5 5 0 1 0 17 12M12 1V3M12 21V23M1 12H3M21 12H23M4 4L6 6M18 18L20 20M4 20L6 18M18 6L20 4',
  reset: 'M4 5V11H10M4 11A8 8 0 1 1 6 18',
  link: 'M14 4H20V10M20 4L10 14M10 5H4V20H19V14',
  download: 'M12 3V15M7 10L12 15L17 10M4 16V20H20V16',
};

function element(tag, text, className) {
  const node = document.createElement(tag);
  if (text) node.textContent = text;
  if (className) node.className = className;
  return node;
}

function icon(name) {
  const node = element('i');
  node.innerHTML = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="' + icons[name] + '"/></svg>';
  return node;
}

function action(label, symbol, click, extra = '') {
  const node = element('button');
  if (symbol) node.append(icon(symbol));
  node.append(element('span', label));
  if (extra) node.append(element('small', extra));
  node.onclick = click;
  return node;
}

const projects = ['Vehicles', 'Stations', 'Equipment'];
const catalog = [
  ['rover', 'Ice rover', 'Vehicles'],
  ['observatory', 'Observatory', 'Stations'],
  ['radio', 'Field radio', 'Equipment'],
  ['skiff', 'Research skiff', 'Vehicles'],
  ['greenhouse', 'Greenhouse', 'Stations'],
  ['camera', 'Field camera', 'Equipment'],
  ['sub', 'Submersible', 'Vehicles'],
  ['beacon', 'Signal beacon', 'Stations'],
  ['compass', 'Brass compass', 'Equipment'],
].map(([key, name, project]) => ({key, name, project, url: 'art/' + key + '.webp'}));

let core, buffer;
const encoder = new TextEncoder();
function search(items, query) {
  const phrase = query.trim().toLowerCase().replace(/\s+/g, ' ');
  if (!phrase) return items;
  function rank(item) {
    const name = item.name.toLowerCase();
    const identity = name + ' ' + item.key;
    const metadata = identity + ' ' + item.project.toLowerCase() + ' image webp';
    // The catalogue is ASCII. Measure the user-entered query in UTF-8 bytes.
    const {read, written} = encoder.encodeInto(metadata + phrase, buffer);
    if (read !== metadata.length + phrase.length) return -1;
    return core.rank(name.length, identity.length, metadata.length, written);
  }
  return items.map(item => ({item, rank: rank(item)})).filter(hit => hit.rank >= 0)
    .sort((a, b) => a.rank - b.rank).map(hit => hit.item);
}

let layout, samples, selected, filter, grouped, rail, expanded;
const incoming = new Set(), seen = new Set(), panes = new Map(), transforms = new Map();
const app = $('#app'), stage = $('#stage'), picture = $('#picture'), query = $('#query');
const tiles = $('#tiles'), popup = $('#popup'), jump = $('#jump'), size = $('#size input');
const isViewer = () => layout === 'gallery' || layout === 'single';
const identity = () => ({zoom: 1, x: 0, y: 0});
function reset() {
  incoming.clear();
  seen.clear();
  panes.clear();
  transforms.clear();
  samples = catalog.slice(0, 6);
  selected = samples[0];
  layout = 'gallery';
  filter = query.value = '';
  expanded = grouped = false;
  rail = true;
  size.value = 3;
  stage.className = '';
  render();
}

function byFilter(key) {
  if (key === 'Incoming') return [...incoming].reverse();
  if (key === 'New') return samples.filter(item => !seen.has(item));
  return key ? samples.filter(item => item.project === key) : samples;
}

function visible() {
  const items = search(byFilter(filter), query.value);
  if (grouped && layout === 'overview' && !filter && !query.value.trim()) {
    items.sort((a, b) => projects.indexOf(a.project) - projects.indexOf(b.project));
  }
  return items;
}

function changeView(view) {
  closePopup();
  expanded = false;
  layout = view;
  if (view === 'projects') {
    filter = query.value = '';
  } else if (isViewer() && !visible().includes(selected)) {
    const first = visible()[0];
    if (first) selected = first;
    else filter = query.value = '';
  }
  if (isViewer() && (filter === 'Incoming' || filter === 'New')) {
    filter = query.value = '';
  }
  render();
}

function choose(item, view = 'gallery') {
  if (filter === 'Incoming' || filter === 'New' || !visible().includes(item)) {
    filter = query.value = '';
  }
  query.value = '';
  selected = item;
  seen.add(item);
  incoming.delete(item);
  panes.set(item.project, item);
  layout = view;
  render();
}

function showFilter(value) {
  filter = value;
  query.value = '';
  if (layout === 'gallery' && projects.includes(filter)) selected = byFilter(filter)[0];
  if (filter === 'Incoming' || filter === 'New') layout = 'overview';
  render();
}

function step(delta) {
  const items = visible();
  const item = items[items.indexOf(selected) + delta];
  if (item) choose(item, layout);
}

function thumbnail(item) {
  const img = element('img');
  img.src = item.url;
  img.alt = '';
  img.draggable = false;
  return img;
}

function badge(project) {
  return element('b', ['▲', '◆', '✿'][projects.indexOf(project)], 'project p' + projects.indexOf(project));
}

function tile(item, compact) {
  const button = element('button', '', 'tile');
  button.dataset.key = item.key;
  button.setAttribute('aria-current', String(item === selected));
  const frame = element('div', '', 'frame');
  frame.append(thumbnail(item));
  const caption = element('span', item.name);
  const detail = element('small', 'Image · ' + item.project);
  if (!seen.has(item)) (compact ? caption : detail).classList.add('unread');
  button.append(frame, caption);
  if (!compact) button.append(detail);
  button.onclick = () => choose(item);
  button.oncontextmenu = event => {
    event.preventDefault();
    openPopup(button, [
      action('Open in Gallery', 'gallery', () => choose(item)),
      action('Open in Single', 'single', () => choose(item, 'single')),
      action('Show ' + item.project, 'folder', () => showFilter(item.project)),
    ], event);
  };
  return button;
}

function library() {
  const list = $('#library');
  list.replaceChildren(element('small', 'Library'));
  for (const key of ['', 'New', 'Incoming', ...projects]) {
    if (key === projects[0]) list.append(element('small', 'Projects'));
    const symbol = {'': 'grid', New: 'spark', Incoming: 'tray'}[key];
    const row = action(key || 'All previews', symbol, () => showFilter(key), String(byFilter(key).length));
    if (!symbol) row.prepend(badge(key));
    row.setAttribute('aria-pressed', String(key === filter));
    list.append(row);
  }
  list.append(action('Jump to…', 'search', openJump, 'Ctrl+K'));
}

function projectPane(project) {
  const items = byFilter(project);
  const pane = element('section', '', 'pane');
  const row = element('div');
  const picker = element('select');
  picker.setAttribute('aria-label', project + ' preview');
  for (const item of items) picker.add(new Option(item.name, item.key));
  picker.value = (panes.get(project) || items[0]).key;
  const open = element('button');
  picker.onchange = () => {
    const item = items[picker.selectedIndex];
    panes.set(project, item);
    open.replaceChildren(thumbnail(item));
    open.setAttribute('aria-label', 'Inspect ' + item.name);
    open.onclick = () => choose(item);
  };
  picker.onchange();
  row.append(badge(project), element('span', project), picker);
  pane.append(row, open);
  return pane;
}

function cover(project) {
  const members = byFilter(project);
  const node = element('button', '', 'tile cover');
  const heading = element('h2', project);
  heading.prepend(badge(project));
  const frame = element('div', '', 'frame');
  frame.append(thumbnail(members[0]));
  const caption = element('span', members.length + ' previews');
  if (members.some(item => !seen.has(item))) caption.className = 'unread';
  node.append(heading, frame, caption);
  node.onclick = () => {
    filter = project;
    choose(members.includes(selected) ? selected : members[0]);
  };
  return node;
}

function collection(items) {
  const panels = layout === 'projects';
  const covers = grouped && !panels && !filter && !query.value.trim();
  $('#collection h1').textContent = panels ? 'Projects' : covers ? 'Collections' : filter || 'All previews';
  $('#count').textContent = panels || covers ? projects.length : items.length;
  tiles.classList.toggle('covers', covers);
  $('#group').setAttribute('aria-pressed', String(grouped));
  $('#group').hidden = !!filter || !!query.value.trim();
  if (panels) {
    tiles.replaceChildren(...projects.map(projectPane));
  } else if (covers) {
    tiles.replaceChildren(...projects.map(cover));
  } else if (!items.length) {
    const empty = element('div', '', 'empty');
    empty.append(icon(query.value ? 'search' : 'tray'),
      element('strong', query.value ? 'No matching previews' : 'Nothing here yet'),
      action('Show all previews', null, () => showFilter('')));
    tiles.replaceChildren(empty);
  } else {
    tiles.replaceChildren(...items.map(item => tile(item, false)));
  }
  resize();
}

function render({reveal = true} = {}) {
  app.dataset.view = layout;
  app.classList.toggle('collapsed', !rail);
  app.classList.toggle('expanded', expanded);
  for (const mode of document.querySelectorAll('button[data-view]')) {
    mode.setAttribute('aria-pressed', String(mode.dataset.view === layout));
  }
  $('#sidebar').setAttribute('aria-pressed', String(rail));
  $('#inbox span').textContent = incoming.size || '';
  $('#inbox').classList.toggle('active', !!incoming.size);
  $('#send').disabled = samples.length === catalog.length;
  $('#send').title = $('#send').disabled ? 'All samples sent. Reset the demo in the menu.' : 'Send a sample preview to the inbox';
  const items = visible();
  if (!isViewer()) {
    if (layout === 'overview') library();
    collection(items);
    return;
  }
  const index = items.indexOf(selected);
  $('#position').textContent = (index + 1) + ' / ' + items.length;
  $('#prev').disabled = index <= 0;
  $('#next').disabled = index === items.length - 1;
  $('#current span').textContent = selected.name;
  if (layout === 'gallery') {
    $('.filter span').textContent = filter || 'All projects';
    const strip = $('#strip');
    // Reuse thumbnail nodes so keyboard focus and scroll survive navigation and sends.
    const rows = new Map([...strip.children].map(row => [row.dataset.key, row]));
    items.forEach((item, index) => {
      const row = rows.get(item.key) || tile(item, true);
      rows.delete(item.key);
      if (row !== strip.children[index]) strip.insertBefore(row, strip.children[index] || null);
      row.setAttribute('aria-current', String(item === selected));
      row.querySelector('span').classList.toggle('unread', !seen.has(item));
    });
    rows.forEach(row => row.remove());
    if (reveal) $('#strip [aria-current=true]')?.scrollIntoView({block:'nearest', inline:'nearest'});
  }
  if (picture.getAttribute('src') !== selected.url) {
    picture.src = selected.url;
    picture.alt = selected.name + ' · ' + selected.project;
  }
  if (!transforms.has(selected)) transforms.set(selected, identity());
  draw();
}

function resize() {
  if (isViewer()) return draw();
  const step = Number(size.value);
  const panels = layout === 'projects';
  const width = tiles.clientWidth;
  const covers = tiles.classList.contains('covers') ? projects.length : 0;
  const columns = panels ? core.projectColumns(width, projects.length) : core.columns(width, step, covers);
  const gap = panels ? 8 : core.gap(step);
  tiles.style.setProperty('--cols', columns);
  tiles.style.setProperty('--gap', gap + 'px');
  const rows = Math.ceil(projects.length / columns);
  tiles.style.setProperty('--pane', Math.max(186, Math.floor((tiles.clientHeight - gap * (rows + 1)) / rows)) + 'px');
}

function draw() {
  if (!picture.naturalWidth || !isViewer()) return;
  const w = stage.clientWidth, h = stage.clientHeight;
  const {zoom, x, y} = transforms.get(selected);
  const scale = core.fit(w, h, picture.naturalWidth, picture.naturalHeight) * zoom;
  picture.style.transform = 'translate(-50%, -50%) translate(' + (x*w) + 'px, ' + (y*h) + 'px) scale(' + scale + ')';
  $('#fit').textContent = zoom === 1 && !x && !y ? 'Fit' : Math.round(100 * zoom) + '%';
  $('#resolution').textContent = picture.naturalWidth + ' × ' + picture.naturalHeight;
}

function zoomBy(factor, x = stage.clientWidth / 2, y = stage.clientHeight / 2) {
  const t = transforms.get(selected);
  const next = core.zoom(t.zoom, factor);
  t.x = core.pan(t.x, stage.clientWidth, x, next / t.zoom);
  t.y = core.pan(t.y, stage.clientHeight, y, next / t.zoom);
  t.zoom = next;
  draw();
}

function fitImage() {
  transforms.set(selected, identity());
  draw();
}

function expand() {
  expanded = !expanded;
  render();
}

let drag;
stage.onpointerdown = event => {
  if (event.button !== 0 || drag) return;
  stage.setPointerCapture(event.pointerId);
  drag = event;
};
stage.onpointermove = event => {
  if (drag?.pointerId !== event.pointerId) return;
  const t = transforms.get(selected);
  t.x += (event.clientX - drag.clientX) / stage.clientWidth;
  t.y += (event.clientY - drag.clientY) / stage.clientHeight;
  drag = event;
  draw();
};
stage.onlostpointercapture = () => { drag = null; };
stage.onwheel = event => {
  event.preventDefault();
  const delta = event.deltaY * (event.deltaMode === 1 ? 16 : 1);
  zoomBy(Math.pow(1.0015, Math.max(-500, Math.min(500, -delta))), event.offsetX, event.offsetY);
};
stage.ondblclick = event => {
  if (transforms.get(selected).zoom === 1) zoomBy(2, event.offsetX, event.offsetY);
  else fitImage();
};
picture.onload = draw;

let popAnchor;
function closePopup() {
  if (!popAnchor) return;
  popup.hidden = true;
  popAnchor.setAttribute('aria-expanded', 'false');
  popAnchor = null;
}

function openPopup(anchor, children, point) {
  const toggle = popAnchor === anchor;
  closePopup();
  if (toggle && !point) return;
  popAnchor = anchor;
  anchor.setAttribute('aria-expanded', 'true');
  popup.replaceChildren(...children);
  popup.hidden = false;
  const rect = anchor.getBoundingClientRect();
  const left = point ? point.clientX : rect.left < innerWidth / 2 ? rect.left : rect.right - popup.offsetWidth;
  const top = point ? point.clientY : rect.top < innerHeight / 2 ? rect.bottom + 5 : rect.top - popup.offsetHeight - 5;
  popup.style.left = Math.max(6, Math.min(left, innerWidth - popup.offsetWidth - 6)) + 'px';
  popup.style.top = Math.max(6, Math.min(top, innerHeight - popup.offsetHeight - 6)) + 'px';
  popup.querySelector('button, a')?.focus({preventScroll:true});
}

document.addEventListener('pointerdown', event => {
  if (!popup.contains(event.target) && !popAnchor?.contains(event.target)) closePopup();
});
document.addEventListener('focusin', event => {
  if (!popup.contains(event.target) && event.target !== popAnchor) closePopup();
});
popup.onclick = event => {
  if (event.target.closest('button, a')) closePopup();
};
window.addEventListener('resize', closePopup);

function openInbox() {
  $('#toast').hidden = true;
  const nodes = [element('h2', 'Incoming previews')];
  if (!incoming.size) {
    nodes.push(element('p', 'Your inbox is empty. Use Send sample to try a background delivery.'));
  } else {
    for (const item of byFilter('Incoming')) {
      const row = action(item.name, null, () => choose(item), item.project);
      row.prepend(thumbnail(item));
      nodes.push(row);
    }
    nodes.push(element('hr'), action('Mark all viewed', 'check', () => {
      incoming.forEach(item => seen.add(item));
      incoming.clear();
      render({reveal:false});
    }));
  }
  openPopup($('#inbox'), nodes);
}

let timer;
function notify(text) {
  const toast = $('#toast');
  toast.textContent = text;
  toast.hidden = false;
  clearTimeout(timer);
  timer = setTimeout(() => { toast.hidden = true; }, 2600);
}

function deliver() {
  const item = catalog[samples.length];
  if (!item) return;
  samples.push(item);
  incoming.add(item);
  render({reveal:false});
  notify(item.name + ' arrived in the inbox');
}

function openMenu() {
  const theme = document.documentElement.classList;
  const repo = 'https://github.com/RaresKeY/asset-preview';
  function link(text, symbol, href) {
    const a = element('a');
    a.append(icon(symbol), element('span', text));
    a.href = href;
    a.target = '_blank';
    a.rel = 'noopener noreferrer';
    return a;
  }
  openPopup($('#menu'), [
    action('Jump to…', 'search', openJump, 'Ctrl+K'),
    action(theme.contains('light') ? 'Dark theme' : 'Light theme', 'sun', () => theme.toggle('light')),
    action('Reset demo', 'reset', () => { reset(); notify('Sample library reset'); }),
    element('hr'),
    link('Download desktop app', 'download', repo + '/releases/latest'),
    link('View on GitHub', 'link', repo),
    element('hr'),
    element('p', 'This demo uses nine sample images. Your files and agents stay disconnected. Reload to start over.'),
  ]);
}

function imageOptions(point) {
  const choices = ['Dark', 'Light', 'Checkerboard'].map((name, index) => {
    const value = ['', 'white', 'checker'][index];
    return action(name + ' background', stage.className === value ? 'check' : 'single', () => { stage.className = value; });
  });
  openPopup($('#more'), [action('Fit image', 'full', fitImage, 'F'), element('hr'), ...choices], point);
}

function jumpResults() {
  const hits = search(samples, $('#jump input').value);
  const results = $('#results');
  results.replaceChildren(...hits.map(item => {
    const row = action(item.name, null, () => { jump.close(); choose(item); }, item.project);
    row.prepend(thumbnail(item));
    return row;
  }));
  if (!hits.length) results.append(element('p', 'No matching previews'));
}
function openJump() {
  closePopup();
  $('#jump input').value = '';
  jumpResults();
  jump.showModal();
}
$('#jump input').oninput = jumpResults;
jump.onclick = event => { if (event.target === jump) jump.close(); };

function find() {
  changeView('overview');
  query.focus();
  query.select();
}

query.oninput = () => {
  const items = visible();
  if (items.length && query.value.trim()) selected = items[0];
  collection(items);
  tiles.scrollTop = 0;
};
size.oninput = resize;
$('#group').onclick = () => { grouped = !grouped; collection(visible()); };
$('#prev').onclick = () => step(-1);
$('#next').onclick = () => step(1);
$('#current').onclick = openJump;
$('#sidebar').onclick = () => { rail = !rail; render(); };
$('#search').onclick = find;
$('#send').onclick = deliver;
$('#inbox').onclick = openInbox;
$('#menu').onclick = openMenu;
$('#incoming').onclick = () => showFilter('Incoming');
$('#new').onclick = () => showFilter('New');
$('.filter').onclick = () => openPopup($('.filter'), ['', ...projects].map(project =>
  action(project || 'All projects', filter === project ? 'check' : 'folder', () => showFilter(project), String(byFilter(project).length))));
$('#fit').onclick = fitImage;
$('#minus').onclick = () => zoomBy(0.8);
$('#plus').onclick = () => zoomBy(1.25);
$('#full').onclick = expand;
$('#more').onclick = () => imageOptions();
stage.oncontextmenu = event => { event.preventDefault(); imageOptions(event); };
for (const mode of document.querySelectorAll('button[data-view]')) {
  mode.onclick = () => changeView(mode.dataset.view);
}

function shortcuts(event) {
  const key = event.key;
  if (jump.open || popAnchor) {
    if (key === 'Escape' && popAnchor) {
      popAnchor.focus();
      closePopup();
    } else if (key === 'Enter' && event.target === $('#jump input')) {
      $('#results button')?.click();
    } else if (key === 'ArrowDown' || key === 'ArrowUp') {
      const rows = [...(jump.open ? jump : popup).querySelectorAll('input, button, a')];
      const index = rows.indexOf(event.target) + (key === 'ArrowDown' ? 1 : -1);
      rows[(index + rows.length) % rows.length]?.focus();
    } else return;
  } else if (event.ctrlKey || event.metaKey) {
    if (key.toLowerCase() === 'f') find();
    else if (key.toLowerCase() === 'k') openJump();
    else return;
  } else if (key === 'Escape') {
    if (expanded) expand();
    else {
      filter = query.value = '';
      query.blur();
      changeView('overview');
    }
  } else if (event.target === query && key === 'Enter' && visible().length) {
    choose(visible()[0]);
  } else if (event.target.matches('input, select') || event.altKey) return;
  else if (key === '/') find();
  else if (!isViewer()) return;
  else if (key === 'ArrowRight' || key === 'ArrowLeft') step(key === 'ArrowRight' ? 1 : -1);
  else if (key.toLowerCase() === 'f') fitImage();
  else if (key === '+' || key === '=') zoomBy(1.25);
  else if (key === '-') zoomBy(0.8);
  else return;
  event.preventDefault();
}

async function start() {
  const response = await fetch('preview.wasm' + new URL(import.meta.url).search);
  if (!response.ok) throw new Error('Viewer unavailable');
  const {instance} = await WebAssembly.instantiate(await response.arrayBuffer());
  core = instance.exports;
  buffer = new Uint8Array(core.memory.buffer, core.input(), core.capacity());
  for (const node of document.querySelectorAll('[data-icon]')) node.append(icon(node.dataset.icon));
  for (const button of document.querySelectorAll('button[title]')) button.setAttribute('aria-label', button.title);
  $('#loading').hidden = true;
  app.hidden = false;
  reset();
  // A grid reflow can itself change the width available beside the scrollbar.
  const watcher = new ResizeObserver(() => requestAnimationFrame(resize));
  watcher.observe(stage);
  watcher.observe(tiles);
  document.addEventListener('keydown', shortcuts);
}
start().catch(error => {
  console.error(error.message, error.stack);
  app.hidden = true;
  $('#loading').hidden = false;
  $('#message').textContent = 'Could not load the viewer. Reload with WebAssembly enabled or try the desktop app.';
});
