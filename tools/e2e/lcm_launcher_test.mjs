// E2E: the Legacy Classic launcher as a player gets it, on Windows: the real package script, the
// real Setup file, the real launcher window (WebView2 over the DevTools protocol) worked with a
// controller, a stand-in game (lcm_launcher/fake_game.rs) and a stand-in RinkSide install.
//
//   node tools/e2e/lcm_launcher_test.mjs <cargo release dir> <run dir>
//
// Needs rustc on PATH. <run dir> is emptied, and gets result.txt and shot-*.png.
//
// What could go wrong, each checked:
//  1. Setup carries nothing, or a damaged release, and still says it worked.
//  2. Setup or the launcher touches RinkSide's settings, install or game folder.
//  3. The launcher or the game is told about RinkSide's server, or connects anywhere.
//  4. The launcher takes over a RinkSide install, or installs into its folder.
//  5. Installing from a RinkSide folder brings its packs and mods along.
//  6. A page, the menus or Play can't be reached with a controller, or a button still held
//     from the game presses something when the launcher comes back to the front.
//  7. A newer Setup breaks a launcher that's open, leaves the old game program in the game
//     folder, or loses the game's settings, mods or saves.
import { spawn, spawnSync, execFileSync } from "node:child_process";
import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const [rust, dirArg] = process.argv.slice(2);
if (!rust || !dirArg) throw new Error("usage: lcm_launcher_test.mjs <cargo release dir> <run dir>");
const dir = path.resolve(dirArg);
const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
fs.rmSync(dir, { recursive: true, force: true });
fs.mkdirSync(dir, { recursive: true });
const at = (...p) => path.join(dir, ...p);
const write = (p, data) => { fs.mkdirSync(path.dirname(p), { recursive: true }); fs.writeFileSync(p, data); };
const read = (p) => { try { return fs.readFileSync(p, "utf8"); } catch { return null; } };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const results = [];
const step = (name, ok, detail = "") => {
  const line = `${ok ? "PASS" : "FAIL"}  ${name}${detail ? `  (${detail})` : ""}`;
  results.push(line);
  console.log(line);
};
// Every file under a folder with its content's hash.
const print = (root) => {
  const out = [];
  const walk = (d) => { for (const e of fs.readdirSync(d, { withFileTypes: true })) {
    const p = path.join(d, e.name);
    if (e.isDirectory()) walk(p); else out.push(`${path.relative(root, p)} ${crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex")}`);
  } };
  walk(root);
  return out.sort().join("\n");
};

// --- The parts: a stand-in game in two builds, a RinkSide payload, a RinkSide install.
const fake = (build, to) => {
  fs.mkdirSync(path.dirname(to), { recursive: true });
  execFileSync("rustc", ["-O", path.join(repo, "tools/e2e/lcm_launcher/fake_game.rs"), "-o", to], { env: { ...process.env, FAKE_BUILD: build }, stdio: "inherit" });
};
const xex = "stand-in xex";
for (const n of ["1", "2"]) {
  fake(n, at(`build${n}/nhllegacy.exe`));
  write(at(`build${n}/rexruntime.dll`), `runtime ${n}`);
  write(at(`build${n}/amd_fidelityfx_vk.dll`), "fsr");
}
for (const f of ["ffmpeg.exe", "ffmpeg-LICENSE.txt", "tunables_schema.tsv", "extractor/fightnight.bms", "extractor/quickbms.exe"]) write(at("base", f), f);
fake("x", at("base/extractor/extract_big_cli.exe"));
write(at("base/manifest.toml"), `[tool]\nversion = "0.40.0"\n[xex]\nsha256 = "${crypto.createHash("sha256").update(xex).digest("hex")}"\nsize_bytes = ${xex.length}\n[port]\nexe = "nhllegacy.exe"\nexe_sha256 = "${"0".repeat(64)}"\n`);
// Windows' own: they land beside the stand-in game, which loads them from there.
for (const f of ["msvcp140.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll", "vcruntime140.dll", "vcruntime140_1.dll"]) {
  fs.mkdirSync(at("crt"), { recursive: true });
  fs.copyFileSync(path.join(process.env.SystemRoot, "System32", f), at("crt", f));
}
const theirs = at("RinkSide game");
write(path.join(theirs, "nhllegacy.exe"), "their game");
write(path.join(theirs, "game/default.xex"), xex);
write(path.join(theirs, "game/boot.big"), "boot");
write(path.join(theirs, "game/_compiled/db/nhlng.db"), "theirs");
write(path.join(theirs, "game/_mods/rosterpack.json"), "{}");
write(path.join(theirs, "game/mods/x.txt"), "x");
const theirCfg = path.join(process.env.APPDATA, "NHLLegacyOnline");
if (!fs.existsSync(theirCfg)) write(path.join(theirCfg, "launcher.json"), JSON.stringify({ token: "their-token", username: "TheirName", install_dir: theirs }));
const before = print(theirs) + print(theirCfg);

// --- Package both versions with the real script.
const pack = (version, build) => {
  const r = spawnSync("powershell", ["-NoProfile", "-ExecutionPolicy", "Bypass", "-File", path.join(repo, "tools/release/package_lcm.ps1"),
    "-Version", version, "-GameBuild", at(build), "-BasePayload", at("base"), "-RustBuild", path.resolve(rust), "-OutDir", at("release"), "-VcCrt", at("crt")], { encoding: "utf8" });
  if (r.status !== 0) throw new Error("package_lcm.ps1: " + r.stdout + r.stderr);
  return at(`release/LegacyClassic-Setup-${version}.exe`);
};
const setup1 = pack("0.1.0", "build1"), setup2 = pack("0.2.0", "build2");

const app = at("Legacy Classic"), ours = at("Our game"), cfg = at("cfg"), picks = at("picks.txt");
const env = { ...process.env, RINKSIDE_CONFIG_DIR: cfg, RINKSIDE_TEST_PICKS: picks, WEBVIEW2_USER_DATA_FOLDER: at("webview") };
const setup = (exe) => spawnSync(exe, ["--silent", "--dir", app, "--no-shortcuts", "--no-open"], { env, encoding: "utf8", timeout: 120000 });

let r = setup(path.join(path.resolve(rust), "rinkside-setup.exe"));
step("a Setup that carries nothing refuses", r.status === 1 && !fs.existsSync(path.join(app, "LegacyClassic.exe")), r.stderr.trim());
const broken = fs.readFileSync(setup1);
const mid = fs.statSync(path.join(path.resolve(rust), "rinkside-setup.exe")).size + 500000;
broken.fill(0, mid, mid + 4096);
write(at("broken.exe"), broken);
r = setup(at("broken.exe"));
step("a damaged Setup refuses", r.status === 1 && !fs.existsSync(path.join(app, "LegacyClassic.exe")), r.stderr.trim());
r = setup(setup1);
step("Setup installs the launcher", r.status === 0 && fs.existsSync(path.join(app, "LegacyClassic.exe")) && fs.existsSync(path.join(app, "payload/nhllegacy.exe")), r.stderr.trim());
step("it leaves nothing half done", !fs.readdirSync(app).some((f) => f.startsWith(".setup")), fs.readdirSync(app).join(", "));

// --- The launcher's window.
let ws, seq = 0, child, triedBasic = false;
const pending = new Map();
const send = (method, params = {}) => new Promise((resolve, reject) => { const id = ++seq; pending.set(id, { resolve, reject }); ws.send(JSON.stringify({ id, method, params })); });
const js = async (expr) => {
  const v = await send("Runtime.evaluate", { expression: `(async () => { ${expr} })()`, awaitPromise: true, returnByValue: true });
  if (v.exceptionDetails) throw new Error(v.exceptionDetails.exception?.description || v.exceptionDetails.text);
  return v.result.value;
};
const state = () => js(`return await window.__TAURI__.core.invoke("snapshot");`);
const until = async (test, ms = 20000) => { const end = Date.now() + ms; while (Date.now() < end) { const s = await state(); if (await test(s)) return s; await sleep(250); } return null; };
const shot = async (name) => { const { data } = await send("Page.captureScreenshot", { format: "png" }); fs.writeFileSync(at(`shot-${name}.png`), Buffer.from(data, "base64")); };
// How the stand-in game says it was started; read once, so the next start's is a new one.
const startedAs = async () => {
  const f = path.join(ours, "started.txt");
  for (let i = 0; i < 40 && !read(f); i++) await sleep(250);
  const text = read(f) || "";
  fs.rmSync(f, { force: true });
  return text;
};
const running = () => {
  const o = spawnSync("tasklist", ["/FI", "IMAGENAME eq LegacyClassic.exe", "/FO", "CSV", "/NH"], { encoding: "utf8" });
  return Number(/"LegacyClassic\.exe","(\d+)"/.exec(o.stdout || "")?.[1] || 0);
};
const stop = async () => { const id = running(); if (id) spawnSync("taskkill", ["/PID", String(id), "/T", "/F"]); for (let i = 0; i < 20 && running(); i++) await sleep(250); };
const open = async (port) => {
  const exe = path.join(app, "LegacyClassic.exe");
  const opts = { env: { ...env, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: `--remote-debugging-port=${port}` }, stdio: "ignore" };
  let target;
  // An administrator's WebView2 (GitHub's runner is one) leaves out the debugging port the
  // environment asks for. There the launcher is started again as a basic user, as players run it.
  for (const start of [() => spawn(exe, [], opts), () => spawn("runas", ["/trustlevel:0x20000", `"${exe}"`], { ...opts, windowsVerbatimArguments: true })]) {
    start();
    for (let i = 0; i < 30 && !target; i++) {
      await sleep(500);
      try { target = (await (await fetch(`http://127.0.0.1:${port}/json`)).json()).find((t) => t.type === "page"); } catch {}
    }
    if (target) break;
    if (!triedBasic) { triedBasic = true; await stop(); }
  }
  child = { pid: running() };
  if (!target) {
    // What was on the screen, and which WebView2 programs ran with what.
    const seen = spawnSync("powershell", ["-NoProfile", "-Command", `Add-Type -AssemblyName System.Windows.Forms, System.Drawing
      $b = [Windows.Forms.Screen]::PrimaryScreen.Bounds; $i = New-Object Drawing.Bitmap $b.Width, $b.Height
      [Drawing.Graphics]::FromImage($i).CopyFromScreen(0, 0, 0, 0, $b.Size); $i.Save('${at("shot-screen.png")}')
      "exit $((Get-Process LegacyClassic -ErrorAction SilentlyContinue).Count) running"
      ([wmisearcher]"select CommandLine from Win32_Process where Name='msedgewebview2.exe'").Get() | ForEach-Object { $_.CommandLine }`], { encoding: "utf8" });
    console.log(seen.stdout, seen.stderr);
  }
  if (!target) throw new Error("the launcher's WebView never answered: " + read(path.join(cfg, "logs/launcher.log")));
  ws = new WebSocket(target.webSocketDebuggerUrl);
  await new Promise((ok, no) => { ws.onopen = ok; ws.onerror = no; });
  ws.onmessage = (m) => { const msg = JSON.parse(m.data), p = pending.get(msg.id); if (p) { pending.delete(msg.id); msg.error ? p.reject(new Error(msg.error.message)) : p.resolve(msg.result); } };
  await send("Emulation.setFocusEmulationEnabled", { enabled: true });
  // A controller the test holds: the page reads it as any other.
  // Set up again on every document, and only used once the launcher's own page has drawn: the
  // window can still be on its blank first one here.
  const rig = `if (!window.rig) { window.rig = { connected: true, buttons: Array.from({ length: 17 }, () => ({ pressed: false, value: 0 })), axes: [0, 0, 0, 0] };
    navigator.getGamepads = () => [window.rig]; }`;
  await send("Page.enable");
  await send("Page.addScriptToEvaluateOnNewDocument", { source: rig });
  for (let i = 0; ; i++) {
    if (await js(`return document.readyState === "complete" && !!window.__TAURI__ && !!document.querySelector("#tabs .on");`).catch(() => false)) break;
    if (i === 80) throw new Error("the launcher's page never drew");
    await sleep(250);
  }
  await js(rig);
  await sleep(300);
};
const close = async () => {
  js(`window.__TAURI__.window.getCurrentWindow().close();`).catch(() => {});
  for (let i = 0; i < 40 && running(); i++) await sleep(250);
  if (running()) { step("the launcher closes", false); await stop(); }
  child = null;
};
const [A, B, LB, RB, START, UP, DOWN, LEFT, RIGHT] = [0, 1, 4, 5, 9, 12, 13, 14, 15];
const pad = async (...buttons) => { for (const b of buttons) {
  await js(`window.rig.buttons[${b}].pressed = true; await new Promise((r) => setTimeout(r, 90)); window.rig.buttons[${b}].pressed = false; await new Promise((r) => setTimeout(r, 140));`);
} };
const focus = () => js(`const e = document.activeElement; return e.id || e.dataset.page || e.textContent.trim();`);
// Works towards a control with the D-pad, the way a player would: up or down to its row, then along it.
const go = async (id) => {
  await pad(DOWN);
  for (let i = 0; i < 60; i++) {
    if ((await focus()) === id) return true;
    await pad(await js(`const a = document.activeElement.getBoundingClientRect(), t = document.getElementById(${JSON.stringify(id)}).getBoundingClientRect();
      if (t.top >= a.bottom) return ${DOWN};
      if (t.bottom <= a.top) return ${UP};
      return t.left > a.left ? ${RIGHT} : ${LEFT};`));
  }
  return false;
};
const connections = () => {
  // netstat lists every connection with its process: proto, local, remote, state, pid.
  const o = spawnSync("netstat", ["-ano", "-p", "TCP"], { encoding: "utf8" });
  const rows = (o.stdout || "").split("\n").map((l) => l.trim().split(/\s+/)).filter((c) => c[0] === "TCP");
  if (!rows.length) return "netstat listed nothing";
  return rows.filter((c) => c[4] === String(child.pid) && !/^(127\.|0\.0\.0\.0)/.test(c[2])).map((c) => c[2]).join(" ");
};

try {
  await open(9341);
  let s = await until((v) => v.page);
  step("no account, no server", s.online === false && s.signed_in === false && s.server === "", `server "${s.server}"`);
  const tabs = await js(`return [...document.querySelectorAll("#tabs button")].filter((b) => b.getClientRects().length).map((b) => b.dataset.page).join(" ");`);
  step("only the pages that work without one", tabs === "Play Install Mods Music Settings", tabs);
  step("opens on Install", s.page === "Install");
  await shot("1-install");

  // 4. A RinkSide install isn't taken over.
  await js(`await window.__TAURI__.core.invoke("call", { action: "install_to_edited", args: { text: ${JSON.stringify(theirs)} } });
    await window.__TAURI__.core.invoke("call", { action: "use_folder", args: {} });`);
  s = await state();
  step("won't use a RinkSide install as its own", !s.installed && s.toast.includes("RinkSide install"), s.toast);
  await js(`await window.__TAURI__.core.invoke("call", { action: "iso_edited", args: { text: ${JSON.stringify(path.join(theirs, "game"))} } });
    await window.__TAURI__.core.invoke("call", { action: "install", args: {} });`);
  s = await until((v) => !v.installing && v.install_failure);
  step("won't install into one", !!s?.install_failure.includes("RinkSide install"), s?.install_failure);
  await js(`await window.__TAURI__.core.invoke("call", { action: "install_to_edited", args: { text: ${JSON.stringify(ours)} } });`);

  // Install with the controller alone (the pickers answer from picks.txt).
  write(picks, theirs + "\n");
  step("controller reaches Folder", await go("isoFolder"), await focus());
  await pad(A);
  s = await until((v) => v.iso_path === theirs);
  step("a folder picked with A", !!s);
  step("controller reaches Install", await go("installBtn"), await focus());
  await shot("2-controller");
  await pad(A);
  s = await until((v) => !v.installing && (v.installed || v.install_failure), 60000);
  step("installs the game", !!s?.installed, s ? s.install_failure + (s.installed ? "" : s.install_log) : "timed out");
  const has = (rel) => fs.existsSync(path.join(ours, rel));
  step("only the disc's files came from the RinkSide folder", has("game/boot.big") && read(path.join(ours, "game/_compiled/db/nhlng.db")) === "db" && !has("game/_mods/rosterpack.json") && !has("game/mods/x.txt"));

  // Every page with RB, a menu, back with B.
  await until((v) => v.page === "Play" && !v.launch_busy);
  await sleep(900);
  const visited = [];
  for (let i = 0; i < 5; i++) { visited.push(await js(`return document.querySelector("#tabs .on").dataset.page;`)); await pad(RB); await sleep(300); }
  step("RB turns through every page", visited.join(" ") === "Play Install Mods Music Settings", visited.join(" "));
  await pad(LB);
  await sleep(500);
  step("controller reaches Big screen", await go("bigSwitch"), await focus());
  const was = (await state()).big_screen;
  await pad(A);
  s = await until((v) => v.big_screen === !was);
  await sleep(700);
  await shot("3-settings");
  step("Big screen switches", !!s);
  await pad(A);
  await until((v) => v.big_screen === was);
  await js(`document.querySelector("#selFps button").focus();`);
  const fps = (await state()).fps_index, next = fps ? fps - 1 : 1;
  await pad(A, fps ? UP : DOWN, A);
  s = await until((v) => v.fps_index === next, 5000);
  step("a drop-down is picked with the controller", !!s, `${fps} to ${(await state()).fps_index}, wanted ${next}`);
  await pad(B);
  await sleep(500);
  step("B goes back to Play", (await js(`return document.querySelector("#tabs .on").dataset.page;`)) === "Play");
  await shot("4-play");

  // Play with Start.
  await pad(START);
  s = await until((v) => v.game_running);
  step("Start starts the game", !!s, (await state()).toast);
  const net = connections();
  // Held from the game: nothing may be pressed when the window comes back.
  await js(`document.hasFocus = () => false; await new Promise((r) => setTimeout(r, 100)); window.rig.buttons[${RB}].pressed = true;
    await new Promise((r) => setTimeout(r, 200)); delete document.hasFocus; await new Promise((r) => setTimeout(r, 400));`);
  step("a button held from the game does nothing here", (await js(`return document.querySelector("#tabs .on").dataset.page;`)) === "Play");
  await js(`window.rig.buttons[${RB}].pressed = false;`);
  const started = await startedAs();
  step("the game isn't told of any server or account", started !== "" && !/^NHL_(MATCH_SERVER|ONLINE|ACCOUNT)/m.test(started), started.replaceAll("\n", " "));
  step("its saves are in our own folder", started.includes(path.join(cfg, "saves", "local")), started.split("\n")[1]);
  step("the launcher has no connection to anywhere", net === "", net);
  await until((v) => !v.game_running);

  // 7. A newer Setup.
  write(path.join(ours, "nhl_enhancements.ini"), "fps_cap=60\nmine=1\n");
  write(path.join(ours, "mods/my-mod/mod.json"), `{"name":"My mod"}`);
  write(path.join(cfg, "saves/local/save.bin"), "save");
  r = setup(setup2);
  step("a newer Setup waits for the launcher to be closed", r.status === 1 && r.stderr.includes("open"), r.stderr.trim());
  await close();
  r = setup(setup2);
  step("then updates it", r.status === 0 && read(path.join(app, "payload/manifest.toml")).includes('"0.2.0"'), r.stderr.trim());
  await open(9341);
  s = await until((v) => v.version === "0.2.0" && !v.update_busy && v.update_note);
  step("the launcher brings the game up to it", !!s && read(path.join(ours, "rexruntime.dll")) === "runtime 2" && fs.readFileSync(path.join(ours, "nhllegacy.exe")).equals(fs.readFileSync(at("build2/nhllegacy.exe"))), s?.update_note);
  step("the game's settings, mods and saves stay", read(path.join(ours, "nhl_enhancements.ini")).includes("mine=1") && !!read(path.join(ours, "mods/my-mod/mod.json")) && read(path.join(cfg, "saves/local/save.bin")) === "save");
  await until((v) => !v.launch_busy);
  await sleep(500);
  await pad(START);
  await until((v) => v.game_running);
  step("Play runs the new build", (await startedAs()).startsWith("build=2"), (await state()).toast);
  await shot("5-updated");
  await until((v) => !v.game_running);
  await close();
} catch (e) {
  step("the run finished", false, e.stack);
  try { await shot("error"); } catch {}
  await stop();
}
step("RinkSide's settings and install are as they were", print(theirs) + print(theirCfg) === before);
const failed = results.filter((l) => l.startsWith("FAIL")).length;
if (failed) console.log("launcher.log:\n" + read(path.join(cfg, "logs/launcher.log")));
fs.writeFileSync(at("result.txt"), results.join("\n") + `\n\n${results.length - failed} passed, ${failed} failed\n`);
console.log(`${results.length - failed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
