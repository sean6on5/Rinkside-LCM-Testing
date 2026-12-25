//! Installing the launcher: the release is a zip on the end of Setup's own file
//! (tools/release/package_lcm.ps1), unpacked into the chosen folder over an older
//! copy, then shortcuts are added. Nothing is downloaded.

use std::io::Read;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};

use rinkside_core::{brand, paths, updater};

type Bundle = zip::ZipArchive<std::io::BufReader<std::fs::File>>;

/// The release this Setup carries. None in one that hasn't been packaged.
fn bundle() -> Option<Bundle> {
    let file = std::fs::File::open(paths::self_path()).ok()?;
    let zip = zip::ZipArchive::new(std::io::BufReader::new(file)).ok()?;
    zip.index_for_name(paths::launcher_name())?;
    Some(zip)
}

/// The version of the release this Setup carries, "" for none.
pub fn bundled_version() -> String {
    let read = || {
        let mut text = String::new();
        bundle()?.by_name("payload/manifest.toml").ok()?.read_to_string(&mut text).ok()?;
        Some(updater::version_in(&text))
    };
    read().unwrap_or_default()
}

/// Where the launcher goes unless the player picks another folder.
pub fn default_folder() -> PathBuf {
    if cfg!(windows) {
        dirs::data_local_dir().unwrap_or_default().join("Programs").join(brand::APP_FOLDER)
    } else {
        dirs::data_dir().unwrap_or_default().join(brand::DATA_FOLDER).join("app")
    }
}

/// A folder picked with Browse: the launcher gets its own folder inside it, unless
/// it already is one.
pub fn folder_for_pick(picked: &Path) -> PathBuf {
    let named = picked.file_name().map(|n| n.to_string_lossy().eq_ignore_ascii_case(brand::APP_FOLDER)).unwrap_or(false);
    if named || picked.join(paths::launcher_name()).is_file() {
        picked.to_path_buf()
    } else {
        picked.join(brand::APP_FOLDER)
    }
}

/// Where Setup remembers the install (so running it again offers to open it).
fn record_file() -> PathBuf {
    paths::config_dir().join("setup.json")
}

pub fn installed_launcher() -> Option<PathBuf> {
    let text = std::fs::read_to_string(record_file()).ok()?;
    let v: serde_json::Value = serde_json::from_str(&text).ok()?;
    let launcher = PathBuf::from(v.get("install_dir")?.as_str()?).join(paths::launcher_name());
    launcher.is_file().then_some(launcher)
}

fn remember(dir: &Path) {
    let v = serde_json::json!({"install_dir": dir.to_string_lossy()});
    let _ = std::fs::write(record_file(), v.to_string());
}

pub struct Progress {
    /// Thousandths.
    pub done: AtomicU32,
    pub unpacking: AtomicBool,
    pub cancel: AtomicBool,
}

impl Default for Progress {
    fn default() -> Self {
        Self { done: AtomicU32::new(0), unpacking: AtomicBool::new(false), cancel: AtomicBool::new(false) }
    }
}

pub struct Options {
    pub dir: PathBuf,
    pub desktop_shortcut: bool,
    pub menu_shortcut: bool,
}

/// Installs; the launcher's path, or what went wrong.
pub fn install(opts: &Options, progress: &Progress) -> Result<PathBuf, String> {
    let zip = bundle().ok_or("This Setup carries nothing to install: use the packaged one")?;
    // The launcher holds this lock while it's open. Its own files can't be replaced then.
    if let Ok(lock) = std::fs::OpenOptions::new().create(true).write(true).truncate(false).open(paths::config_dir().join("launcher.lock")) {
        if matches!(lock.try_lock(), Err(std::fs::TryLockError::WouldBlock)) {
            return Err(format!("{} is open. Close it and try again", brand::NAME));
        }
    }
    std::fs::create_dir_all(&opts.dir).map_err(|e| cant_write(&opts.dir, &e))?;
    let probe = opts.dir.join(".setup-write-test");
    std::fs::write(&probe, b"").map_err(|e| cant_write(&opts.dir, &e))?;
    let _ = std::fs::remove_file(&probe);

    // Unpacked beside its place first, so a damaged or cancelled Setup leaves the copy there whole.
    let work = tempfile::Builder::new()
        .prefix(".setup-")
        .tempdir_in(&opts.dir)
        .map_err(|e| cant_write(&opts.dir, &e))?;
    unpack(zip, work.path(), progress)?;
    progress.unpacking.store(true, Ordering::Relaxed);
    swap_in(work.path(), &opts.dir).map_err(|e| {
        format!("Couldn't copy {} into {} ({e}). Close it and the game, then try again", brand::NAME, opts.dir.display())
    })?;
    progress.done.store(1000, Ordering::Relaxed);
    let launcher = opts.dir.join(paths::launcher_name());
    remember(&opts.dir);
    if opts.desktop_shortcut || opts.menu_shortcut {
        add_shortcuts(&launcher, opts.desktop_shortcut, opts.menu_shortcut);
    }
    Ok(launcher)
}

fn cant_write(dir: &Path, e: &std::io::Error) -> String {
    format!("Couldn't write to {} ({e}). Pick a folder you own, for example in your user folder", dir.display())
}

fn unpack(mut zip: Bundle, into: &Path, progress: &Progress) -> Result<(), String> {
    let damaged = |e: &dyn std::fmt::Display| format!("Couldn't unpack Setup ({e}). Copy it to this PC again");
    let total = zip.decompressed_size().unwrap_or(0).max(1);
    let mut done = 0u128;
    let mut buf = vec![0u8; 1 << 20];
    for i in 0..zip.len() {
        let mut f = zip.by_index(i).map_err(|e| damaged(&e))?;
        let name = f.name().map_err(|e| damaged(&e))?.into_owned();
        let to = rinkside_core::join_rel(into, &name).ok_or_else(|| damaged(&name))?;
        if f.is_dir() {
            std::fs::create_dir_all(&to).map_err(|e| damaged(&e))?;
            continue;
        }
        if let Some(parent) = to.parent() {
            std::fs::create_dir_all(parent).map_err(|e| damaged(&e))?;
        }
        let mut out = std::fs::File::create(&to).map_err(|e| damaged(&e))?;
        loop {
            if progress.cancel.load(Ordering::Relaxed) {
                return Err("cancelled".into());
            }
            let n = f.read(&mut buf).map_err(|e| damaged(&e))?; // checks the file's CRC at its end
            if n == 0 {
                break;
            }
            std::io::Write::write_all(&mut out, &buf[..n]).map_err(|e| damaged(&e))?;
            done += n as u128;
            progress.done.store((done * 980 / total).min(980) as u32, Ordering::Relaxed);
        }
        #[cfg(unix)]
        if let Some(mode) = f.unix_mode() {
            use std::os::unix::fs::PermissionsExt;
            let _ = std::fs::set_permissions(&to, std::fs::Permissions::from_mode(mode | 0o600));
        }
    }
    Ok(())
}

/// Moves everything at the top of `from` into `to`, in place of what's there by that name
/// (payload/ as a whole, so a file a release dropped goes). All or nothing: if one can't be
/// replaced, the old ones come back. The game, if it's in `to`, isn't touched.
fn swap_in(from: &Path, to: &Path) -> std::io::Result<()> {
    let aside = tempfile::Builder::new().prefix(".setup-old-").tempdir_in(to)?;
    let mut moved: Vec<(PathBuf, PathBuf, bool)> = Vec::new();
    for e in std::fs::read_dir(from)? {
        let e = e?;
        let (target, old) = (to.join(e.file_name()), aside.path().join(e.file_name()));
        let had = target.exists();
        let done = if had { std::fs::rename(&target, &old) } else { Ok(()) };
        let done = done.and_then(|()| {
            moved.push((target.clone(), old, had));
            std::fs::rename(e.path(), &target)
        });
        if let Err(e) = done {
            for (target, old, had) in moved.into_iter().rev() {
                let _ = if target.is_dir() { std::fs::remove_dir_all(&target) } else { std::fs::remove_file(&target) };
                if had {
                    let _ = std::fs::rename(&old, &target);
                }
            }
            return Err(e);
        }
    }
    Ok(())
}

#[cfg(windows)]
fn add_shortcuts(launcher: &Path, desktop: bool, menu: bool) {
    let mut places = Vec::new();
    if desktop {
        places.extend(dirs::desktop_dir());
    }
    if menu {
        places.extend(dirs::data_dir().map(|d| d.join("Microsoft").join("Windows").join("Start Menu").join("Programs")));
    }
    for dir in places {
        if let Ok(mut link) = mslnk::ShellLink::new(launcher) {
            link.set_working_dir(launcher.parent().map(|p| p.to_string_lossy().into_owned()));
            link.set_name(Some(format!("{} - NHL Legacy", brand::NAME)));
            let _ = link.create_lnk(dir.join(format!("{}.lnk", brand::NAME)));
        }
    }
}

#[cfg(not(windows))]
fn add_shortcuts(launcher: &Path, desktop: bool, menu: bool) {
    use std::os::unix::fs::PermissionsExt;
    // The icon beside the launcher, for the menu entry.
    let icon = launcher.with_file_name("legacy-classic.png");
    let _ = std::fs::write(&icon, include_bytes!("../icons/icon.png"));
    let quote = |p: &Path| format!("\"{}\"", p.to_string_lossy().replace('"', "\\\""));
    let entry = format!(
        "[Desktop Entry]\nType=Application\nName={}\nComment=NHL Legacy\nExec={}\nPath={}\nIcon={}\nTerminal=false\nCategories=Game;\n",
        brand::NAME,
        quote(launcher),
        launcher.parent().map(|p| p.to_string_lossy().into_owned()).unwrap_or_default(),
        icon.to_string_lossy()
    );
    let mut places = Vec::new();
    if menu {
        places.extend(dirs::data_dir().map(|d| d.join("applications")));
    }
    if desktop {
        places.extend(dirs::desktop_dir());
    }
    for dir in places {
        let _ = std::fs::create_dir_all(&dir);
        let file = dir.join("legacy-classic.desktop");
        if std::fs::write(&file, &entry).is_ok() {
            let _ = std::fs::set_permissions(&file, std::fs::Permissions::from_mode(0o755));
        }
    }
}
