//! Whose launcher this is: the name, folders and online switch that make this
//! fork a separate program from RinkSide. Everything that has to differ for the
//! two to sit side by side on one PC is here.

/// Shown in windows, shortcuts and messages.
pub const NAME: &str = "Legacy Classic";

/// Whether the launcher and the game talk to RinkSide's server. Off in this fork:
/// - its updater replaces every file that differs from RinkSide's release, so it
///   would put their game over ours;
/// - its rosters and pictures are RinkSide's, ours come from the mod;
/// - a changed game can't play in step with theirs, and its crash reports would
///   land with developers who can't use them.
///
/// Off: no account, always offline, `Config::server` is empty, and `http` refuses
/// RinkSide's hosts whatever asks for them. New versions come with a newer Setup.
pub const ONLINE: bool = false;

/// The settings and saves folder under %APPDATA% (~/.config). RinkSide's is NHLLegacyOnline.
pub const CONFIG_FOLDER: &str = "LegacyClassic";
/// The folder for the Proton prefix under ~/.local/share.
pub const DATA_FOLDER: &str = "LegacyClassic";
/// The folder Setup installs into.
pub const APP_FOLDER: &str = "Legacy Classic";
/// The launcher's file name in a release.
pub const LAUNCHER: &str = if cfg!(windows) { "LegacyClassic.exe" } else { "legacy-classic" };

/// In every game folder our installer makes. The launcher only uses folders that have
/// it: a RinkSide install has none, and ours would put its game over that one's.
pub const INSTALL_MARKER: &str = ".legacy-classic";
