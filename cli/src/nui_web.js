// SIX M: put into snakepot.com's pages in the in-game phone (nui.rs, PhoneWeb) before they load. The mouse arrow (the
// game hides Windows' own), the d-pad and the keys the pad helper sends, and Escape / F1 back to the phone.
(function () {
  if (window.top !== window) return;               // the wallet's own frame is left alone
  window.SIXM_PHONE = 1;                            // the site: show the phone's layout
  const tell = (m) => { try { window.ipc.postMessage(JSON.stringify(m)); } catch (_) {} };
  window.sixmPhone = { back: () => tell({ t: 'back' }), keep: (on) => tell({ t: 'keep', on: on ? '1' : '0' }) };
  let ptr = null, hl = null;
  const PICK = 'button:not([disabled]), input:not([type=hidden]), select, textarea, a[href], [role=button]';
  function start() {
    if (ptr || !document.documentElement) return;
    const css = document.createElement('style');
    css.textContent = '*{cursor:none!important}.sixm-hl{outline:3px solid #ffd23f!important;outline-offset:2px}::-webkit-scrollbar{width:0;height:0}';
    document.documentElement.appendChild(css);
    ptr = document.createElement('div');
    ptr.style.cssText = 'position:fixed;left:0;top:0;z-index:2147483647;pointer-events:none;display:none';
    ptr.innerHTML = '<svg width="24" height="24" viewBox="0 0 24 24"><path d="M3 2 L19 13.6 L12.2 14.4 L16.1 22 L12.9 23.4 L9.1 15.8 L3 20.6 Z" fill="#fff" stroke="#000" stroke-width="1.5" stroke-linejoin="round"/></svg>';
    document.documentElement.appendChild(ptr);
  }
  document.addEventListener('DOMContentLoaded', start);
  addEventListener('mousemove', (e) => { start(); if (!ptr) return; ptr.style.display = 'block'; ptr.style.transform = 'translate(' + (e.clientX - 3) + 'px,' + (e.clientY - 2) + 'px)'; }, { capture: true, passive: true });
  document.addEventListener('mouseleave', () => { if (ptr) ptr.style.display = 'none'; });
  const seen = (el) => { const r = el.getBoundingClientRect(), st = getComputedStyle(el); return r.width > 3 && r.height > 3 && st.visibility !== 'hidden' && st.display !== 'none' && st.pointerEvents !== 'none'; };
  function mark(el) { if (hl) hl.classList.remove('sixm-hl'); hl = el || null; if (hl) { hl.classList.add('sixm-hl'); hl.scrollIntoView({ block: 'center' }); } }
  function move(dx, dy) {
    const all = [...document.querySelectorAll(PICK)].filter(seen);
    if (!all.length) { scrollBy(0, dy * 160); return; }
    if (!hl || !all.includes(hl)) { mark(all[0]); return; }
    const a = hl.getBoundingClientRect(), ax = a.left + a.width / 2, ay = a.top + a.height / 2;
    let best = null, score = Infinity;
    for (const el of all) {
      if (el === hl) continue;
      const b = el.getBoundingClientRect(), x = b.left + b.width / 2 - ax, y = b.top + b.height / 2 - ay, along = x * dx + y * dy;
      if (along <= 2) continue;
      const s = along + (Math.abs(x * dy) + Math.abs(y * dx)) * 2.5;
      if (s < score) { score = s; best = el; }
    }
    if (best) mark(best); else scrollBy(0, dy * 160);
  }
  document.addEventListener('keydown', (e) => {
    const at = document.activeElement, typing = at && /^(INPUT|TEXTAREA)$/.test(at.tagName);
    if (e.key === 'Escape' || e.key === 'F13') { e.preventDefault(); if (typing) at.blur(); else tell({ t: 'back' }); return; }
    if (e.key === 'F1') { e.preventDefault(); tell({ t: 'close' }); return; }
    // Typing with a box marked goes into that box: the key itself follows the focus.
    if (!typing && hl && seen(hl) && /^(INPUT|TEXTAREA)$/.test(hl.tagName) && e.key.length === 1 && !e.ctrlKey && !e.altKey) { hl.focus(); return; }
    const d = { ArrowUp: [0, -1], ArrowDown: [0, 1], ArrowLeft: [-1, 0], ArrowRight: [1, 0] }[e.key];
    if (d && !(typing && d[0])) { e.preventDefault(); if (typing) at.blur(); move(d[0], d[1]); return; }
    if (e.key === 'Enter' && !typing && hl && seen(hl)) { e.preventDefault(); if (/^(INPUT|TEXTAREA|SELECT)$/.test(hl.tagName)) hl.focus(); else hl.click(); }
  }, true);
})();
