'use strict';
// URL の #dark でダーク表示にする
function applyTheme() {
  document.documentElement.classList.toggle('dark', location.hash === '#dark');
}
window.addEventListener('hashchange', applyTheme);
applyTheme();

function chip(name, degree) {
  return `<div class="chip">${name}<small>${degree}</small></div>`;
}
function chips(list) {
  return list.map(([n, d]) => chip(n, d)).join('');
}
function btns(list, on, cls = 'sm') {
  return list.map((t, i) => `<span class="btn ${cls}${i === on ? ' on' : ''}">${t}</span>`).join('');
}

const DIATONIC = [['C', 'I'], ['Dm', 'IIm'], ['Em', 'IIIm'], ['F', 'IV'], ['G', 'V'], ['Am', 'VIm'], ['Bdim', 'VIIdim'], ['Rest', 'N.C.']];
const NEXT = [['G', 'V'], ['F', 'IV'], ['Am', 'VIm'], ['Dm', 'IIm']];
const BORROW = [['Fm', 'IVm'], ['Ab', 'bVI'], ['Bb', 'bVII'], ['Eb', 'bIII'], ['Cm', 'Im'], ['Gm', 'Vm']];
const TEMPLATES = ['王道進行 (4536)', '丸サ進行', '小室進行', 'カノン進行'];

// 中央のタイムライン。opts.cross: 小節またぎ, opts.end: 曲末表示, opts.cursor: 挿入位置
function timeline(opts = {}) {
  const ruler = [1, 2, 3, 4, 5].map(n => `<span>${n}</span>`).join('');
  const cards = opts.cross
    ? '<div class="cc">C<small>I</small></div><div class="cc sel cross">Am（小節またぎ）<small>VIm</small></div><div class="cc">F<small>IV</small></div>'
    : '<div class="cc">C<small>I</small></div><div class="cc sel">G<small>V</small></div><div class="cc">Am<small>VIm</small></div><div class="cc">F<small>IV</small></div>';
  const notes = [[2, 190, 156], [2, 230, 156], [2, 270, 156], [162, 170, 156], [162, 210, 156], [162, 250, 156], [322, 180, 156], [322, 230, 156], [322, 270, 156], [482, 190, 156], [482, 230, 156], [482, 250, 156]]
    .map(([x, y, w]) => `<div class="note" style="left:${x}px;top:${y - 70}px;width:${w}px"></div>`).join('');
  const end = opts.end ? '<div class="end"></div><div class="endlbl">ここで終わり</div>' : '';
  const cursor = opts.cursor ? '<div class="cursor" style="left:640px"></div>' : '';
  return `<div class="ruler">${ruler}</div><div class="line">${end}<div class="cards">${cards}</div>${notes}${cursor}</div>`;
}
