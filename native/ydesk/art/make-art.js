// YDesk's own soft icons: milky rounded shapes on creamy tiles (user, 2026-11-30). Writes art.html (the atlas) and settings-icon.html;
// Edge's headless screenshot makes settings-art.png and settings-icon.png of them (scripts/Native/Make-SettingsIcon.ps1).
const fs = require('fs'), path = require('path');
const T = 'M512 24C700 24 828 40 908 116S1000 324 1000 512 984 828 908 908 700 1000 512 1000 196 984 116 908 24 700 24 512 40 196 116 116 324 24 512 24Z';
// ground (top, bottom), glow, shadow, object (top, bottom), accent (from, to)
const P = {
  blue: [['#dcecff', '#a9c6f5'], '#cdb9f5', '#5673b8', ['#ffffff', '#e6efff'], ['#9dbdf7', '#7f9ff0']],
  lilac: [['#e9e3fb', '#b9b1ea'], '#f3bfd6', '#6258a8', ['#ffffff', '#f0eaff'], ['#c0b2f2', '#9a8fe4']],
  cream: [['#fdfaf6', '#e6e1ea'], '#d9d2f2', '#7d7596', ['#ffffff', '#f4f3fb'], ['#a9c4f6', '#b5a2ec']],
  mint: [['#dff6f1', '#a3d8d6'], '#a9c9f3', '#3f8089', ['#ffffff', '#e9f8f7'], ['#93d8cf', '#7fb4e6']],
  peach: [['#ffeadd', '#f3bfb4'], '#d9a9d6', '#a8606a', ['#fffdfb', '#ffeee8'], ['#f7c0ae', '#e79cae']],
  rose: [['#ffe5ec', '#f0b6cb'], '#c9b3f0', '#a3587c', ['#ffffff', '#fff0f5'], ['#f4b0c6', '#d995d2']],
  sky: [['#dcf3ff', '#a2d3f2'], '#b9b8f4', '#3f7fae', ['#ffffff', '#e8f6ff'], ['#8fcdf3', '#86a6ee']],
  grey: [['#eef0f5', '#bfc6d4'], '#c9c3de', '#5d6880', ['#ffffff', '#eef1f7'], ['#a9b5cc', '#8f97bb']],
  amber: [['#fff1d6', '#f2cf9a'], '#f0b3a6', '#9a6f3a', ['#fffdf8', '#fff4e2'], ['#f5c98a', '#eda58c']],
  red: [['#ffe3df', '#f1b0ab'], '#e0a3cb', '#a04f55', ['#ffffff', '#fff0ee'], ['#f2a39c', '#df8296']],
};
const R = (x, y, w, h, r) => `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${r}"/>`;
const C = (x, y, r) => `<circle cx="${x}" cy="${y}" r="${r}"/>`;
const L = (d, w) => `<path d="${d}" class="l" stroke-width="${w}"/>`;   // a line with round ends
const F = d => `<path d="${d}" fill-rule="evenodd"/>`;
function petals(cx, cy, k) {
  const n = 8, rr = [];
  for (let i = 0; i < 720; i++) { const a = i * Math.PI / 360, s = Math.PI * 2 / n, b = ((a + s / 2) % s) - s / 2, d = 104 * 104 - (224 * Math.sin(b)) ** 2; rr.push(224 * Math.cos(b) + (d > 0 ? Math.sqrt(d) : 0)); }
  let g = '';
  rr.forEach((_, i) => { let s = 0, w = 0; for (let j = -9; j <= 9; j++) { const e = Math.exp(-j * j / 40); s += rr[(i + j + 720) % 720] * e; w += e; } const a = i * Math.PI / 360; g += (i ? 'L' : 'M') + (cx + k * s / w * Math.sin(a)).toFixed(1) + ' ' + (cy - k * s / w * Math.cos(a)).toFixed(1); });
  return F(g + 'Z');
}
const gear = [petals(512, 512, 1), C(512, 512, 122)];
const folder = R(196, 300, 360, 250, 90) + R(196, 372, 632, 400, 110);
const doc = R(290, 200, 444, 624, 120);
const win = R(206, 252, 612, 520, 130);
const corners = L('M240 400V330A90 90 0 0 1 330 240H400M624 240H694A90 90 0 0 1 784 330V400M784 624V694A90 90 0 0 1 694 784H624M400 784H330A90 90 0 0 1 240 694V624', 76);
const sliders = { body: '', custom: p => [[352, 640], [512, 390], [672, 580]].map(([y, x]) => `<rect x="216" y="${y - 36}" width="592" height="72" rx="36" fill="${p[2]}" opacity=".14"/><rect x="216" y="${y - 36}" width="${x - 216}" height="72" rx="36" fill="url(#a)" opacity=".9"/><g filter="url(#ds)" fill="url(#o)">${C(x, y, 68)}</g>`).join('') };
const knob = { custom: () => `<circle cx="512" cy="512" r="318" fill="none" stroke="#fff" stroke-opacity=".38" stroke-width="54"/><path d="M287 737A318 318 0 0 1 512 194 318 318 0 0 1 806 391" fill="none" stroke="url(#o)" stroke-width="54" stroke-linecap="round"/><g filter="url(#ds)" fill="url(#o)">${C(512, 512, 218)}</g><circle cx="598" cy="426" r="36" fill="url(#a)"/>` };
// name: palette, white shape, accent
const I = {
  settings: ['lilac', ...gear], general: ['blue', ...gear],
  appearance: ['rose', C(512, 512, 300), C(400, 420, 56) + C(540, 350, 56) + C(654, 452, 56) + C(606, 640, 92)],
  dock: ['sky', R(150, 500, 724, 250, 125), C(300, 625, 66) + C(512, 625, 66) + C(724, 625, 66)],
  statusbar: ['mint', win, R(290, 336, 444, 84, 42)],
  tools: ['cream', sliders], toolkit: ['mint', knob], search: ['grey', L('M620 620L756 756', 96) + `<circle cx="462" cy="462" r="196" class="l" stroke-width="92"/>`, ''],
  fancyzones: ['blue', R(206, 226, 290, 572, 100) + R(540, 226, 278, 270, 100), R(540, 540, 278, 258, 100)],
  alwaysontop: ['blue', R(206, 420, 612, 380, 120), L('M512 330V190M430 262L512 180L594 262', 70)],
  cropandlock: ['blue', L('M330 190V600A94 94 0 0 0 424 694H834', 88), L('M190 330H600A94 94 0 0 1 694 424V834', 88)],
  grabandmove: ['blue', L('M512 250V774M250 512H774M428 310L512 226L596 310M428 714L512 798L596 714M310 428L226 512L310 596M714 428L798 512L714 596', 72), C(512, 512, 66)],
  windowarrange: ['blue', R(330, 330, 480, 440, 120), R(214, 244, 350, 300, 100)],
  findmymouse: ['rose', `<circle cx="512" cy="512" r="262" class="l" stroke-width="84"/>`, C(512, 512, 116)],
  mousehighlighter: ['rose', L('M392 632L684 300', 168), L('M330 800H700', 76)],
  quickaccent: ['rose', L('M336 770L512 356L688 770M410 640H614', 88), L('M470 222L560 160', 76)],
  awake: ['peach', R(226, 400, 440, 380, 140) + `<path d="M640 480H690A92 92 0 0 1 690 664H640" class="l" stroke-width="72"/>`, L('M360 312V230M520 312V230', 64)],
  colorpicker: ['peach', L('M420 604L640 384', 128) + C(690, 334, 110), L('M330 694L300 724', 96)],
  peek: ['peach', F('M150 512C250 350 380 270 512 270S774 350 874 512C774 674 644 754 512 754S250 674 150 512Z'), C(512, 512, 124)],
  textextractor: ['peach', corners, L('M400 410H624M512 410V640', 72)],
  advancedpaste: ['peach', R(266, 250, 492, 574, 120), R(394, 188, 236, 130, 65) + L('M400 500H624M400 630H540', 60)],
  shortcutguide: ['peach', R(160, 310, 704, 420, 130), C(320, 446, 40) + C(448, 446, 40) + C(576, 446, 40) + C(704, 446, 40) + L('M380 600H644', 70)],
  measure: ['peach', `<g transform="rotate(-38 512 512)">${R(160, 392, 704, 240, 84)}</g>`, `<g transform="rotate(-38 512 512)">${L('M300 420V500M440 420V540M580 420V500M720 420V540', 48)}</g>`],
  cmdpal: ['peach', win, L('M340 430L440 512L340 594M530 600H680', 64)],
  fileexplorer: ['mint', folder, R(290, 520, 444, 76, 38)],
  filelocksmith: ['mint', R(246, 440, 532, 370, 120) + `<path d="M360 470V380A152 152 0 0 1 664 380V470" class="l" stroke-width="78"/>`, C(512, 612, 66)],
  imageresizer: ['mint', R(196, 246, 632, 532, 130), C(380, 412, 62) + F('M260 690L420 530Q452 500 484 530L560 606L622 548Q654 520 686 550L766 630V650Q766 716 700 716H326Q260 716 260 690Z')],
  powerrename: ['mint', R(170, 372, 684, 280, 120), L('M330 590L410 426L490 590', 56) + L('M640 440V584', 56)],
  newplus: ['mint', doc, L('M512 400V624M400 512H624', 78)],
  classicmenu: ['mint', R(266, 196, 492, 632, 120), L('M374 366H650M374 512H650M374 658H540', 66)],
  folderpicker: ['mint', folder, L('M410 590L490 666L630 520', 72)],
  filesizes: ['mint', folder, R(330, 590, 84, 90, 42) + R(470, 530, 84, 150, 42) + R(610, 470, 84, 210, 42)],
  envvars: ['lilac', L('M420 270C300 270 400 480 270 512C400 544 300 754 420 754M604 270C724 270 624 480 754 512C624 544 724 754 604 754', 78), C(512, 512, 54)],
  registrypreview: ['lilac', R(220, 220, 270, 270, 92) + R(220, 534, 270, 270, 92) + R(534, 534, 270, 270, 92), R(548, 206, 256, 256, 92)],
  resredirect: ['lilac', L('M260 400H724M630 296L734 400L630 504', 78), L('M764 640H300M394 544L290 640L394 736', 70)],
  wheel: ['cream', R(330, 180, 364, 664, 182), R(474, 300, 76, 190, 38)],
  modules: ['blue', R(220, 220, 270, 270, 92) + R(534, 220, 270, 270, 92) + R(220, 534, 270, 270, 92), R(548, 548, 256, 256, 92)],
  safe: ['mint', F('M512 170C600 240 700 270 800 276C812 560 720 760 512 856C304 760 212 560 224 276C324 270 424 240 512 170Z'), L('M410 520L490 600L630 440', 72)],
  power: ['red', L('M356 340A256 256 0 1 0 668 340', 88), L('M512 200V500', 88)],
  close: ['grey', L('M346 346L678 678M678 346L346 678', 96), ''],
  info: ['amber', C(512, 512, 290), L('M512 500V650', 72) + C(512, 380, 46)],
  edit: ['blue', L('M352 672L664 360', 150), L('M300 800H724', 64)],
};
function svg(name, size, id) {
  const [pal, body, accent] = I[name], p = P[pal];
  const art = body.custom ? body.custom(p) : `<g filter="url(#ds)" fill="url(#o)" stroke="url(#o)" class="b">${body}</g><g fill="url(#a)" stroke="url(#a)" class="b">${accent}</g>`;
  return `<svg xmlns="http://www.w3.org/2000/svg" width="${size}" height="${size}" viewBox="0 0 1024 1024"><style>.b{stroke-width:0}.b .l{fill:none;stroke-linecap:round;stroke-linejoin:round}.b rect,.b circle:not(.l),.b path:not(.l){stroke:none}</style><defs><clipPath id="t"><path d="${T}"/></clipPath>
<linearGradient id="b" x1="0" y1="0" x2=".5" y2="1"><stop offset="0" stop-color="${p[0][0]}"/><stop offset="1" stop-color="${p[0][1]}"/></linearGradient>
<linearGradient id="o" x1="300" y1="160" x2="620" y2="860" gradientUnits="userSpaceOnUse"><stop offset="0" stop-color="${p[3][0]}"/><stop offset="1" stop-color="${p[3][1]}"/></linearGradient>
<linearGradient id="a" x1="240" y1="240" x2="780" y2="800" gradientUnits="userSpaceOnUse"><stop offset="0" stop-color="${p[4][0]}"/><stop offset="1" stop-color="${p[4][1]}"/></linearGradient>
<filter id="ds" x="-40%" y="-40%" width="180%" height="190%" filterUnits="userSpaceOnUse" primitiveUnits="userSpaceOnUse"><feDropShadow dx="0" dy="30" stdDeviation="26" flood-color="${p[2]}" flood-opacity=".5"/></filter>
<filter id="s2" x="-60%" y="-60%" width="220%" height="220%"><feGaussianBlur stdDeviation="16"/></filter><filter id="g" x="-100%" y="-100%" width="300%" height="300%"><feGaussianBlur stdDeviation="120"/></filter></defs>
<g clip-path="url(#t)"><rect width="1024" height="1024" fill="url(#b)"/><circle cx="860" cy="900" r="280" fill="${p[1]}" opacity=".8" filter="url(#g)"/><circle cx="180" cy="90" r="240" fill="#fff" opacity=".75" filter="url(#g)"/>${art}<path d="${T}" fill="none" stroke="#fff" stroke-width="34" opacity=".5" filter="url(#s2)"/></g></svg>`.replace(/url\(#(\w+)\)/g, `url(#$1${id})`).replace(/ id="(\w+)"/g, ` id="$1${id}"`);
}
const names = Object.keys(I), cell = 128, cols = 8, rows = Math.ceil(names.length / cols);
const head = '<!doctype html><meta charset="utf-8"><style>html,body{margin:0;background:transparent;overflow:hidden}svg{position:absolute}</style>';
fs.writeFileSync(path.join(__dirname, 'art.html'), head + names.map((n, i) => `<div style="position:absolute;left:${i % cols * cell}px;top:${Math.floor(i / cols) * cell}px">${svg(n, cell, 'x' + i)}</div>`).join('\n'));
fs.writeFileSync(path.join(__dirname, 'settings-icon.html'), head + svg('settings', 1024, 'x'));
fs.writeFileSync(path.join(__dirname, '..', 'src', 'soft_art_names.h'), `// Written by native/ydesk/art/make-art.js: the cells of settings-art.png, row by row.\n#pragma once\nnamespace ydesk {\ninline constexpr int kArtCell = ${cell}, kArtColumns = ${cols};\ninline constexpr wchar_t const* kArtNames[] = {${names.map(n => `L"${n}"`).join(', ')}};\n}  // namespace ydesk\n`);
console.log(cols * cell, rows * cell, names.length);
