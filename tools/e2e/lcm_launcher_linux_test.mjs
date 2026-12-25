// E2E: Legacy Classic on Linux as a player gets it: the real package script, the real Setup
// AppImage, the real launcher window (WebKitWebDriver) worked with a controller, and a stand-in
// game (lcm_launcher/fake_game.rs, a Windows program) run by the system's wine.
//
//   xvfb-run -a node tools/e2e/lcm_launcher_linux_test.mjs <launcher/target/linux> <run dir>
//
// Needs a recent wine (9; Ubuntu 22.04's wine 6 can't load what rustc makes), WebKitWebDriver, python3, FUSE, and rustc with the x86_64-pc-windows-gnu target and
// mingw. <run dir> is emptied (it is also the test's home folder), and gets result.txt and shot-*.png.
//
// What could go wrong, each checked:
//  1. An AppImage with the release on its end doesn't start, doesn't find the release, or
//     installs programs that aren't executable. A damaged one still says it worked.
//  2. The menu entry doesn't start the launcher.
//  3. The launcher's window doesn't open, shows pages that need a server, or has no controller.
//  4. With no Proton or wine it tries anyway instead of saying what to install.
//  5. The archive unpacker doesn't run under wine, or not with spaces in the paths.
//  6. The game gets the AppImage's own libraries, a server or account, or a wrong saves folder.
//  7. Steam's Proton isn't found, isn't preferred over wine, or lacks what it needs to start.
//  8. A newer Setup breaks a launcher that's open, leaves the old game program, or loses the
//     game's settings or saves.
//  9. The launcher connects somewhere.
import { spawn, spawnSync, execFileSync } from "node:child_process";
import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const [binArg, dirArg] = process.argv.slice(2);
if (!binArg || !dirArg) throw new Error("usage: lcm_launcher_linux_test.mjs <launcher/target/linux> <run dir>");
const bin = path.resolve(binArg), dir = path.resolve(dirArg);
const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
fs.rmSync(dir, { recursive: true, force: true });
fs.mkdirSync(dir, { recursive: true });
const at = (...p) => path.join(dir, ...p);
const write = (p, data, mode) => { fs.mkdirSync(path.dirname(p), { recursive: true }); fs.writeFileSync(p, data, { mode }); };
const read = (p) => { try { return fs.readFileSync(p, "utf8"); } catch { return null; } };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const results = [];
const step = (name, ok, detail = "") => {
  results.push(`${ok ? "PASS" : "FAIL"}  ${name}${detail ? `  (${String(detail).trim()})` : ""}`);
  console.log(results.at(-1));
};

// --- Two Windows releases around a stand-in game, repackaged for Linux by the real script.
const xex = "stand-in xex";
const release = (version, build) => {
  const stage = at(`windows-${version}`), win = at(`LegacyClassic-Setup-${version}.exe`);
  const fake = (to) => { fs.mkdirSync(path.dirname(to), { recursive: true }); execFileSync("rustc", ["-O", "--target", "x86_64-pc-windows-gnu", path.join(repo, "tools/e2e/lcm_launcher/fake_game.rs"), "-o", to], { env: { ...process.env, FAKE_BUILD: build }, stdio: "inherit" }); };
  fake(path.join(stage, "payload/nhllegacy.exe"));
  fs.mkdirSync(path.join(stage, "payload/extractor"));
  fs.copyFileSync(path.join(stage, "payload/nhllegacy.exe"), path.join(stage, "payload/extractor/extract_big_cli.exe"));
  for (const f of ["LegacyClassic.exe", "nhl-legacy-builder.exe", "README.txt", "THIRD-PARTY-NOTICES.txt", "payload/amd_fidelityfx_vk.dll", "payload/ffmpeg.exe",
    "payload/msvcp140.dll", "payload/vcruntime140_1.dll", "payload/tunables_schema.tsv", "payload/extractor/fightnight.bms", "payload/extractor/quickbms.exe"]) write(path.join(stage, f), `windows ${f}`);
  write(path.join(stage, "payload/rexruntime.dll"), `runtime ${build}`);
  write(path.join(stage, "payload/manifest.toml"), `[tool]\nversion = "${version}"\n[xex]\nsha256 = "${crypto.createHash("sha256").update(xex).digest("hex")}"\nsize_bytes = ${xex.length}\n[port]\nexe = "nhllegacy.exe"\nexe_sha256 = "${"0".repeat(64)}"\n`);
  // A program with a zip on its end, as package_lcm.ps1 makes it.
  execFileSync("python3", ["-c", "import shutil,sys; z=shutil.make_archive(sys.argv[1],'zip',sys.argv[1]); open(sys.argv[2],'wb').write(b'MZ'*5000+open(z,'rb').read())", stage, win]);
  execFileSync("python3", [path.join(repo, "tools/release/package_lcm_linux.py"), "--windows-setup", win, "--linux-bin", bin, "--out", at("release")], { stdio: "inherit" });
  return at(`release/LegacyClassic-Setup-${version}.AppImage`);
};
const setup1 = release("0.1.0", "1"), setup2 = release("0.2.0", "2");
const disc = at("My disc files");
write(path.join(disc, "default.xex"), xex);
write(path.join(disc, "boot.big"), "boot");

const home = at("home"), app = at("Legacy Classic"), ours = at("Our game"), cfg = path.join(home, ".config/LegacyClassic"), picks = at("picks.txt");
fs.mkdirSync(home);
const env = { ...process.env, HOME: home, RINKSIDE_TEST_PICKS: picks, WINEDEBUG: "-all", TMPDIR: "/tmp" }; // TMPDIR: some wines crash when it reaches them
for (const v of ["XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "APPIMAGE", "APPDIR"]) delete env[v];
const setup = (exe, ...more) => spawnSync(exe, ["--silent", "--dir", app, "--no-open", ...more], { env, encoding: "utf8", timeout: 120000 });

let r = setup(path.join(bin, "rinkside-setup"));
step("a Setup that carries nothing refuses", r.status === 1 && !fs.existsSync(path.join(app, "legacy-classic")), r.stderr);
const broken = fs.readFileSync(setup1), mid = fs.statSync(path.join(bin, "rinkside-setup")).size + 500000;
broken.fill(0, mid, mid + 4096);
write(at("broken.AppImage"), broken, 0o755);
r = setup(at("broken.AppImage"));
step("a damaged Setup refuses", r.status === 1 && !fs.existsSync(path.join(app, "legacy-classic")), r.stderr);
fs.rmSync(at("broken.AppImage"));
r = setup(setup1);
const executable = (f) => { try { fs.accessSync(path.join(app, f), fs.constants.X_OK); return true; } catch { return false; } };
step("Setup installs programs that can run", r.status === 0 && executable("legacy-classic") && executable("nhl-legacy-builder"), r.stderr);
const files = fs.readdirSync(app, { recursive: true });
step("nothing of Windows' launcher or runtime came along", !files.some((f) => /LegacyClassic\.exe|builder\.exe|msvcp140|vcruntime140|\.setup/.test(f)) && files.includes("payload/nhllegacy.exe"));
const entry = read(path.join(home, ".local/share/applications/legacy-classic.desktop")) || "";
const starts = /^Exec="(.*)"$/m.exec(entry)?.[1], icon = /^Icon=(.*)$/m.exec(entry)?.[1];
step("the menu entry starts the launcher", starts === path.join(app, "legacy-classic") && fs.existsSync(icon || ""), starts);

// --- The launcher's window, through WebKitWebDriver.
const PORT = 4555;
let session = null;
const driver = spawn("WebKitWebDriver", [`--port=${PORT}`], { env: { ...env, TAURI_AUTOMATION: "true", TAURI_WEBVIEW_AUTOMATION: "true" }, stdio: "ignore" });
const wd = async (method, url, body) => {
  const res = await fetch(`http://127.0.0.1:${PORT}${url}`, { method, body: body && JSON.stringify(body) });
  const { value } = await res.json();
  if (value?.error) throw new Error(`${value.error}: ${value.message}`);
  return value;
};
const js = async (code) => {
  const v = await wd("POST", `/session/${session}/execute/async`, { args: [], script: `const done = arguments[arguments.length - 1];
    (async () => { ${code} })().then((v) => done({ v }), (e) => done({ e: String(e?.stack || e) }));` });
  if (v?.e) throw new Error(v.e);
  return v?.v;
};
const call = (action, args = {}) => js(`return await window.__TAURI__.core.invoke("call", ${JSON.stringify({ action, args })});`);
const state = () => js(`return await window.__TAURI__.core.invoke("snapshot");`);
const until = async (test, ms = 20000) => { const end = Date.now() + ms; while (Date.now() < end) { const s = await state(); if (await test(s)) return s; await sleep(250); } return null; };
const shot = async (name) => fs.writeFileSync(at(`shot-${name}.png`), Buffer.from(await wd("GET", `/session/${session}/screenshot`), "base64"));
// The launcher's processes: the AppImage's own program, not the driver or this test.
const launcherPids = () => fs.readdirSync("/proc").filter((p) => /^\d+$/.test(p)).filter((p) => { try { return /\/usr\/bin\/rinkside$/.test(fs.readlinkSync(`/proc/${p}/exe`)); } catch { return false; } });
const open = async () => {
  for (let i = 0; ; i++) {
    try { await fetch(`http://127.0.0.1:${PORT}/status`); break; } catch (e) { if (i === 40) throw e; await sleep(250); }
  }
  session = (await wd("POST", "/session", { capabilities: { alwaysMatch: { "webkitgtk:browserOptions": { binary: path.join(app, "legacy-classic"), args: [] } } } })).sessionId;
  for (let i = 0; ; i++) {
    if (await js(`return document.readyState === "complete" && !!window.__TAURI__ && !!document.querySelector("#tabs .on");`).catch(() => false)) break;
    if (i === 80) throw new Error("the launcher's page never drew");
    await sleep(250);
  }
  // A controller the test holds: the page reads it as any other. (There's no window manager to give focus.)
  await js(`window.hasPads = typeof navigator.getGamepads === "function"; document.hasFocus = () => true;
    window.rig = { connected: true, buttons: Array.from({ length: 17 }, () => ({ pressed: false, value: 0 })), axes: [0, 0, 0, 0] };
    window.polls = 0; navigator.getGamepads = () => { window.polls++; return [window.rig]; };`);
  await sleep(1000);
};
const close = async () => {
  await wd("DELETE", `/session/${session}`).catch(() => {});
  for (let i = 0; i < 40 && launcherPids().length; i++) await sleep(250);
  if (launcherPids().length) { step("the launcher closes", false); for (const p of launcherPids()) process.kill(Number(p)); await sleep(500); }
};
const [RB, START] = [5, 9];
// Held until the page has read it: a window still opening reads the controller only now and then.
const pad = (b) => js(`const read = async (n) => { for (const from = window.polls; window.polls < from + n;) await new Promise((r) => setTimeout(r, 20)); };
  await read(3); window.rig.buttons[${b}].pressed = true; await read(3); window.rig.buttons[${b}].pressed = false; await read(3);`);
const page = () => js(`return document.querySelector("#tabs .on").dataset.page;`);
// How the stand-in game says it was started; read once, so the next start's is a new one.
const startedAs = async () => {
  const f = path.join(ours, "started.txt");
  for (let i = 0; i < 240 && !read(f); i++) await sleep(250);
  const text = read(f) || "";
  fs.rmSync(f, { force: true });
  return text;
};
// Connections of the launcher's processes to anywhere but this PC.
const connections = () => {
  const own = new Set(launcherPids().flatMap((p) => fs.readdirSync(`/proc/${p}/fd`).map((fd) => { try { return /socket:\[(\d+)\]/.exec(fs.readlinkSync(`/proc/${p}/fd/${fd}`))?.[1]; } catch { return null; } })));
  return ["tcp", "tcp6"].flatMap((t) => (read(`/proc/net/${t}`) || "").trim().split("\n").slice(1)).map((l) => l.trim().split(/\s+/))
    .filter((c) => own.has(c[9]) && c[3] !== "0A" && !/^(0100007F|0+:|0{24}0100007F|0{31}1)/.test(c[2])).map((c) => c[2]).join(" ");
};

try {
  await open();
  let s = await until((v) => v.page);
  step("no account, no server", s.online === false && s.signed_in === false && s.server === "", `server "${s.server}"`);
  step("this system's WebKit has controllers", await js(`return window.hasPads;`));
  await call("navigate", { page: "Install" });
  const visited = [];
  for (let i = 0; i < 5; i++) {
    const was = await page();
    visited.push(was);
    await pad(RB);
    await until(async () => (await page()) !== was, 5000);
  }
  step("RB turns through every page", new Set(visited).size === 5 && ["Play", "Install", "Mods", "Music", "Settings"].every((p) => visited.includes(p)), visited.join(" "));

  // 5. Installs from the disc's files, unpacking under wine.
  await call("install_to_edited", { text: ours });
  await call("iso_edited", { text: disc });
  await call("install");
  s = await until((v) => !v.installing && (v.installed || v.install_failure), 120000);
  step("installs the game, unpacking under wine", !!s?.installed && read(path.join(ours, "game/_compiled/db/nhlng.db")) === "db", s ? s.install_failure + (s.installed ? "" : s.install_log) : "timed out");
  await shot("1-installed");
  s = await until((v) => v.page === "Play" && !v.launch_busy && !v.update_busy);
  step("Settings names wine", s?.runner_names.some((n) => n.startsWith("Wine (")), s?.runner_names.join(", "));

  // 6. Play with wine.
  await pad(START);
  s = await until((v) => v.game_running);
  step("Start starts the game", !!s, (await state()).toast);
  const net = connections();
  let started = await startedAs();
  step("under wine", started.startsWith("build=1"), started.split("\n")[0]);
  step("the game isn't told of any server or account", started !== "" && !/^NHL_(MATCH_SERVER|ONLINE|ACCOUNT)/m.test(started), started.replaceAll("\n", " "));
  step("its saves are in our own folder", started.includes("Z:" + path.join(cfg, "saves/local").replaceAll("/", "\\")), started.split("\n")[1]);
  step("the launcher has no connection to anywhere", net === "", net);
  await until((v) => !v.game_running, 60000);
  await close();

  // 7. Steam with two Protons: stand-ins that note their environment and hand over to wine.
  const steam = path.join(home, ".local/share/Steam"), seen = at("proton.txt");
  for (const n of ["Proton 9.0 (Beta)", "Proton 11.0"]) write(path.join(steam, "steamapps/common", n, "proton"),
    `#!/bin/bash\n{ echo "$0"; echo "$1"; env; } > '${seen}'\nshift\nunset TMPDIR\nexport WINEPREFIX="$STEAM_COMPAT_DATA_PATH/pfx"\nexec wine "$@"\n`, 0o755);
  await open();
  await until((v) => v.page === "Play" && !v.launch_busy && !v.update_busy);
  await pad(START);
  await until((v) => v.game_running);
  started = await startedAs();
  const proton = read(seen) || "";
  step("Play uses the newest Proton", started.startsWith("build=1") && proton.startsWith(path.join(steam, "steamapps/common/Proton 11.0/proton") + "\nrun\n"), proton.split("\n")[0] || (await state()).toast);
  step("Proton knows its Steam and prefix", proton.includes(`STEAM_COMPAT_CLIENT_INSTALL_PATH=${steam}\n`) && proton.includes(`STEAM_COMPAT_DATA_PATH=${path.join(home, ".local/share/LegacyClassic/prefix")}\n`));
  const leaked = proton.split("\n").filter((l) => /^(APPIMAGE|APPDIR|PYTHONHOME|GTK_PATH)=|\/\.mount_/.test(l));
  step("nothing of the AppImage reaches it", proton !== "" && !leaked.length, leaked.join(" "));
  await shot("2-play");
  await until((v) => !v.game_running, 60000);

  // 8. A newer Setup.
  write(path.join(ours, "nhl_enhancements.ini"), "fps_cap=60\nmine=1\n");
  write(path.join(cfg, "saves/local/save.bin"), "save");
  r = setup(setup2);
  step("a newer Setup waits for the launcher to be closed", r.status === 1 && r.stderr.includes("open"), r.stderr);
  await close();
  r = setup(setup2);
  step("then updates it", r.status === 0 && read(path.join(app, "payload/manifest.toml")).includes('"0.2.0"'), r.stderr);
  await open();
  s = await until((v) => v.version === "0.2.0" && !v.update_busy && v.update_note);
  step("the launcher brings the game up to it", !!s && read(path.join(ours, "rexruntime.dll")) === "runtime 2" && fs.readFileSync(path.join(ours, "nhllegacy.exe")).equals(fs.readFileSync(at("windows-0.2.0/payload/nhllegacy.exe"))), s?.update_note);
  step("the game's settings and saves stay", read(path.join(ours, "nhl_enhancements.ini")).includes("mine=1") && read(path.join(cfg, "saves/local/save.bin")) === "save");
  await close();

  // 4. Nothing to run the game with.
  fs.rmSync(steam, { recursive: true });
  const bare = at("bare-path");
  fs.mkdirSync(bare);
  for (const d of ["/usr/bin", "/bin"]) for (const f of fs.readdirSync(d)) if (!/^wine/.test(f)) try { fs.symlinkSync(path.join(d, f), path.join(bare, f)); } catch {}
  write(at("no-wine.sh"), `#!/bin/sh\nPATH='${bare}' exec '${path.join(app, "legacy-classic")}'\n`, 0o755);
  const real = path.join(app, "legacy-classic");
  session = (await wd("POST", "/session", { capabilities: { alwaysMatch: { "webkitgtk:browserOptions": { binary: at("no-wine.sh"), args: [] } } } })).sessionId;
  for (let i = 0; i < 80 && !(await js(`return !!window.__TAURI__ && !!document.querySelector("#tabs .on");`).catch(() => false)); i++) await sleep(250);
  s = await until((v) => v.page === "Play" && !v.launch_busy && !v.update_busy);
  await call("play_offline");
  s = await until((v) => /Proton/.test(v.toast), 8000);
  step("without Proton or wine it says what to install", !!s && fs.existsSync(real), s?.toast || (await state()).toast);
  await shot("3-nothing-to-run-it");
  await close();
} catch (e) {
  step("the run finished", false, e.stack);
  try { await shot("error"); } catch {}
  for (const p of launcherPids()) process.kill(Number(p));
}
driver.kill();
spawnSync("wineserver", ["-k"], { env: { ...env, WINEPREFIX: path.join(home, ".local/share/LegacyClassic/prefix/pfx") } });
const failed = results.filter((l) => l.startsWith("FAIL")).length;
if (failed) console.log("launcher.log:\n" + read(path.join(cfg, "logs/launcher.log")));
fs.writeFileSync(at("result.txt"), results.join("\n") + `\n\n${results.length - failed} passed, ${failed} failed\n`);
console.log(`${results.length - failed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
