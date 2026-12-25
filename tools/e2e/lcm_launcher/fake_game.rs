// Stands in for the game's programs in lcm_launcher_test.mjs, by its own file name:
// nhllegacy.exe writes how it was started (started.json) and stays open for a moment;
// extract_big_cli.exe writes the unpacked tree the launcher expects.
use std::{env, fs, path::Path, thread, time::Duration};

const BUILD: &str = env!("FAKE_BUILD");

fn main() {
    let args: Vec<String> = env::args().collect();
    let exe = env::current_exe().unwrap();
    if exe.file_stem().unwrap() == "extract_big_cli" {
        let at = args.iter().position(|a| a == "--target").expect("--target");
        let db = Path::new(&args[at + 1]).join("db");
        fs::create_dir_all(&db).unwrap();
        fs::write(db.join("nhlng.db"), "db").unwrap();
        println!("[extract-big] [1/1] extracting boot.big");
        return;
    }
    let mut out = format!("build={BUILD}\nargs={}\n", args[1..].join("|"));
    for (k, v) in env::vars().filter(|(k, _)| k.starts_with("NHL_")) {
        out += &format!("{k}={v}\n");
    }
    fs::write(exe.with_file_name("started.txt"), out).unwrap();
    thread::sleep(Duration::from_secs(4));
}
