//! Disk cache for scaled images, so later launches skip the slow decoding.
//! Everything here can be deleted at any time; it is rebuilt on demand.

use gtk::gdk_pixbuf::Pixbuf;
use std::collections::hash_map::DefaultHasher;
use std::hash::{Hash, Hasher};
use std::path::{Path, PathBuf};

const LIMIT_BYTES: u64 = 100 * 1024 * 1024;

fn directory() -> PathBuf {
    gtk::glib::user_cache_dir().join("aurel-settings")
}

/// Cache file for `source` rendered as `variant`. The source's size and
/// modification time are part of the name, so a changed file is re-read.
pub fn entry(source: &Path, variant: &str) -> Option<PathBuf> {
    let meta = std::fs::metadata(source).ok()?;
    let mut hasher = DefaultHasher::new();
    (source, meta.len(), meta.modified().ok()?, variant).hash(&mut hasher);
    Some(directory().join(format!("{:016x}", hasher.finish())))
}

pub fn load(entry: &Path) -> Option<Pixbuf> {
    Pixbuf::from_file(entry).ok()
}

/// Images with transparency are stored as PNG, the rest as much faster JPEG.
pub fn store(entry: &Path, image: &Pixbuf) {
    if std::fs::create_dir_all(directory()).is_err() {
        return;
    }
    let partial = entry.with_extension("part");
    let saved = if image.has_alpha() {
        image.savev(&partial, "png", &[("compression", "1")])
    } else {
        image.savev(&partial, "jpeg", &[("quality", "92")])
    };
    if saved.is_ok() {
        let _ = std::fs::rename(&partial, entry);
    } else {
        let _ = std::fs::remove_file(&partial);
    }
}

/// Removes the oldest entries once the cache grows past its limit.
pub fn prune() {
    let directory = directory();
    std::thread::spawn(move || {
        let Ok(entries) = std::fs::read_dir(directory) else { return };
        let mut files: Vec<_> = entries
            .flatten()
            .filter_map(|entry| {
                let meta = entry.metadata().ok()?;
                Some((meta.modified().ok()?, meta.len(), entry.path()))
            })
            .collect();
        files.sort_by(|left, right| right.0.cmp(&left.0));
        let mut total = 0;
        for (_, size, path) in files {
            total += size;
            if total > LIMIT_BYTES {
                let _ = std::fs::remove_file(path);
            }
        }
    });
}
