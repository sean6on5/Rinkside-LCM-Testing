// The window by controller: a handheld or a PC under a TV has no mouse at hand.
// Used by the launcher (index.html) and by Setup (its main.rs injects this file).
// D-pad or left stick moves to the nearest button in that direction, A presses,
// B goes back, LB/RB turn the pages, the right stick scrolls, Start is the page's
// big button. It works on the page as it is: no element needs to know about it.
(() => {
  "use strict";
  const A = 0, B = 1, LB = 4, RB = 5, START = 9, UP = 12, DOWN = 13, LEFT = 14, RIGHT = 15;
  const FIRST_REPEAT = 380, REPEAT = 110; // ms a direction is held before it repeats, then between steps
  const root = document.documentElement;
  const seen = (el) => el.getClientRects().length > 0 && getComputedStyle(el).visibility !== "hidden";
  const openMenu = () => document.querySelector(".menu:not(.closing)");
  const key = (k) => document.dispatchEvent(new KeyboardEvent("keydown", { key: k, bubbles: true, cancelable: true }));

  let cur = null;       // where the player is; kept when a redraw or B takes the focus away
  let curBox = null;    // where that was on screen, to go on from if it's gone
  let down = new Set(), nextAt = new Map();
  let armed = false;    // buttons count only once all were let go after the window got focus

  function targets() {
    const page = document.querySelector(".page:not([hidden])");
    return [...document.querySelectorAll("button, input, a[href], select, textarea")].filter((el) =>
      !el.disabled && seen(el) && !el.closest(".menu") && (!el.closest(".page") || el.closest(".page") === page));
  }
  function place(el) {
    cur = el;
    el.focus({ preventScroll: true });
    el.scrollIntoView({ block: "nearest", inline: "nearest" });
    // Room around it, so the text that goes with a row's button shows too.
    const page = el.closest(".page"), r = el.getBoundingClientRect();
    if (page) {
      const p = page.getBoundingClientRect();
      if (r.top < p.top + 90) page.scrollTop -= p.top + 90 - r.top;
      if (r.bottom > p.bottom - 90) page.scrollTop += r.bottom - (p.bottom - 90);
    }
    curBox = el.getBoundingClientRect();
  }
  function first() {
    const all = targets();
    return all.find((el) => el.closest(".page") && el.classList.contains("block"))
      || all.find((el) => el.closest(".page")) || all[0];
  }
  function here() {
    const f = document.activeElement;
    if (f && f !== document.body && targets().includes(f)) cur = f;
    if (cur && cur.isConnected && !cur.disabled && seen(cur)) return cur.getBoundingClientRect();
    return null;
  }

  function move(dir) {
    const menu = openMenu();
    if (menu) {
      if (dir === UP || dir === DOWN) {
        key(dir === UP ? "ArrowUp" : "ArrowDown");
        const on = menu.querySelector(".hl");
        if (on) on.scrollIntoView({ block: "nearest" });
      }
      return;
    }
    const from = here() || curBox;
    if (!from) { const f = first(); if (f) place(f); return; }
    const el = document.activeElement;
    if (el && el.type === "range" && (dir === LEFT || dir === RIGHT)) {
      if (dir === LEFT) el.stepDown(); else el.stepUp();
      el.dispatchEvent(new Event("input", { bubbles: true }));
      el.dispatchEvent(new Event("change", { bubbles: true }));
      return;
    }
    const across = dir === LEFT || dir === RIGHT, sign = dir === UP || dir === LEFT ? -1 : 1;
    let best = null, bestCost = Infinity;
    for (const t of targets()) {
      if (t === cur) continue;
      const r = t.getBoundingClientRect();
      // How far ahead it starts, and how far it is off the line of the current one.
      const [a0, a1, b0, b1, c0, c1, d0, d1] = across
        ? [from.left, from.right, r.left, r.right, from.top, from.bottom, r.top, r.bottom]
        : [from.top, from.bottom, r.top, r.bottom, from.left, from.right, r.left, r.right];
      if (((b0 + b1) - (a0 + a1)) * sign <= 2) continue;
      const ahead = Math.max(0, sign > 0 ? b0 - a1 : a0 - b1);
      const off = Math.max(0, d0 - c1, c0 - d1);
      if (across && off > 0) continue; // left and right stay on the row
      const cost = ahead + off * 0.35 + Math.abs((d0 + d1) - (c0 + c1)) * 0.02;
      if (cost < bestCost) { best = t; bestCost = cost; }
    }
    if (best) place(best);
  }
  function turnPage(by) {
    const tabs = [...document.querySelectorAll("#tabs button[data-page]")].filter(seen);
    if (!tabs.length) return;
    const at = tabs.findIndex((t) => t.classList.contains("on"));
    tabs[(at + by + tabs.length) % tabs.length].click();
    cur = curBox = null;
    requestAnimationFrame(() => { const f = first(); if (f) place(f); });
  }
  function press(b) {
    const menu = openMenu();
    if (b === A) {
      if (menu) { key("Enter"); return; }
      if (!here()) { const f = first(); if (f) place(f); return; }
      cur.focus({ preventScroll: true });
      if (!cur.matches("input:not([type=range])")) cur.click();
    } else if (b === B) {
      if (menu) { key("Escape"); return; }
      const f = document.activeElement;
      if (f && f.matches("input:not([type=range])")) { f.blur(); return; }
      const tabs = [...document.querySelectorAll("#tabs button[data-page]")].filter(seen);
      if (tabs.length && !tabs[0].classList.contains("on")) { tabs[0].click(); cur = curBox = null; }
    } else if (b === LB || b === RB) {
      if (!menu) turnPage(b === LB ? -1 : 1);
    } else if (b === START && !menu) {
      const go = targets().find((el) => el.closest(".page") && el.classList.contains("block"));
      if (go) { place(go); go.click(); }
    }
  }

  const style = document.createElement("style");
  style.textContent = `
    :root.pad :focus { outline: 4px solid var(--red) !important; outline-offset: 3px; }
    :root.pad .field:focus-within { outline: 4px solid var(--red); outline-offset: 3px; }
    :root.pad .field input:focus { outline: none !important; }
    .pad-hints { display: none; position: fixed; z-index: 60; right: 20px; bottom: 14px; gap: 14px;
      padding: 8px 14px; border-radius: 999px; background: var(--ink); color: var(--ground); font-size: 12.5px; font-weight: 600; pointer-events: none; }
    :root.pad .pad-hints { display: flex; }
    .pad-hints b { display: inline-block; min-width: 20px; margin-right: 6px; padding: 1px 6px; border-radius: 999px;
      background: var(--ground); color: var(--ink); text-align: center; font-weight: 800; }`;
  function dress() {
    if (style.isConnected) return;
    document.head.appendChild(style);
    const hints = document.createElement("div");
    hints.className = "pad-hints";
    hints.setAttribute("aria-hidden", "true");
    const tabs = !!document.querySelector("#tabs");
    hints.innerHTML = "<span><b>A</b>Select</span>" + (tabs ? "<span><b>B</b>Back</span><span><b>LB</b><b>RB</b>Pages</span>" : "");
    document.body.appendChild(hints);
  }
  function using(on) {
    if (on) dress();
    root.classList.toggle("pad", on);
  }
  // The mouse takes over again as soon as it's used.
  addEventListener("mousemove", (e) => { if (e.movementX || e.movementY) using(false); });

  function poll() {
    const pads = [...(navigator.getGamepads ? navigator.getGamepads() : [])].filter((p) => p && p.connected);
    // The game has the controller while its window is in front.
    if (!pads.length || !document.hasFocus()) { armed = false; down.clear(); return; }
    const now = new Set();
    let scroll = 0;
    for (const p of pads) {
      for (const b of [A, B, LB, RB, START, UP, DOWN, LEFT, RIGHT]) if (p.buttons[b] && p.buttons[b].pressed) now.add(b);
      const [x = 0, y = 0, , ry = 0] = p.axes;
      if (Math.max(Math.abs(x), Math.abs(y)) > 0.6) now.add(Math.abs(x) > Math.abs(y) ? (x < 0 ? LEFT : RIGHT) : (y < 0 ? UP : DOWN));
      if (Math.abs(ry) > 0.25) scroll = ry;
    }
    if (!armed) { armed = now.size === 0; down = now; return; }
    if (now.size || scroll) using(true);
    if (scroll) {
      const page = openMenu() || document.querySelector(".page:not([hidden])");
      if (page) page.scrollTop += scroll * 26;
    }
    const t = performance.now();
    for (const b of now) {
      const dir = b >= UP;
      if (!down.has(b)) {
        nextAt.set(b, t + FIRST_REPEAT);
        if (dir) move(b); else press(b);
      } else if (dir && t >= nextAt.get(b)) {
        nextAt.set(b, t + REPEAT);
        move(b);
      }
    }
    down = now;
  }
  setInterval(poll, 16);
})();
