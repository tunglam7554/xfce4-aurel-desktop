//! Storage device discovery (`lsblk` + `statvfs`), async usage analysis,
//! temporary file/cache/trash inspection, and safe cleanup operations.

use gtk::gio;
use gtk::glib;
use gtk::prelude::*;
use std::collections::{BTreeMap, HashSet};
use std::ffi::{c_char, CString};
use std::path::{Path, PathBuf};
use std::process::Command;

#[repr(C)]
struct StatVfs {
    f_bsize: u64,
    f_frsize: u64,
    f_blocks: u64,
    f_bfree: u64,
    f_bavail: u64,
    f_files: u64,
    f_ffree: u64,
    f_favail: u64,
    f_fsid: u64,
    f_flag: u64,
    f_namemax: u64,
    __f_spare: [i32; 6],
}

extern "C" {
    fn statvfs(path: *const c_char, buf: *mut StatVfs) -> i32;
}

/// High-level physical storage type.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DriveKind {
    Ssd,
    Hdd,
    Usb,
    Removable,
    Unknown,
}

impl DriveKind {
    pub fn label(self) -> &'static str {
        match self {
            Self::Ssd => "SSD",
            Self::Hdd => "HDD",
            Self::Usb => "USB Drive",
            Self::Removable => "Removable Storage",
            Self::Unknown => "Storage",
        }
    }

    pub fn icon(self) -> &'static str {
        match self {
            Self::Usb | Self::Removable => "drive-removable-media-symbolic",
            Self::Ssd | Self::Hdd | Self::Unknown => "drive-harddisk-symbolic",
        }
    }
}

/// A discovered partition or storage volume.
#[derive(Clone, Debug)]
pub struct StorageVolume {
    pub id: String,
    pub display_name: String,
    pub device_model: String,
    pub mount_point: Option<String>,
    pub fs_type: String,
    pub drive_kind: DriveKind,
    pub total_bytes: u64,
    pub used_bytes: u64,
    pub available_bytes: u64,
    pub is_primary: bool,
}

impl StorageVolume {
    pub fn is_mounted(&self) -> bool {
        self.mount_point.is_some()
    }

    pub fn used_fraction(&self) -> f64 {
        if self.total_bytes == 0 {
            0.0
        } else {
            (self.used_bytes as f64 / self.total_bytes as f64).clamp(0.0, 1.0)
        }
    }

    pub fn status_label(&self) -> &'static str {
        if self.is_mounted() {
            "Mounted"
        } else {
            "Not mounted"
        }
    }
}

/// Usage breakdown category.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum UsageCategory {
    Applications,
    Documents,
    Downloads,
    Pictures,
    Videos,
    Music,
    Other,
    System,
}

impl UsageCategory {
    pub fn title(self) -> &'static str {
        match self {
            Self::Applications => "Applications",
            Self::Documents => "Documents",
            Self::Downloads => "Downloads",
            Self::Pictures => "Pictures",
            Self::Videos => "Videos",
            Self::Music => "Music",
            Self::Other => "Other Files",
            Self::System => "System Files",
        }
    }

    pub fn icon(self) -> &'static str {
        match self {
            Self::Applications => "applications-system-symbolic",
            Self::Documents => "folder-documents-symbolic",
            Self::Downloads => "folder-download-symbolic",
            Self::Pictures => "folder-pictures-symbolic",
            Self::Videos => "folder-videos-symbolic",
            Self::Music => "folder-music-symbolic",
            Self::Other => "folder-symbolic",
            Self::System => "drive-harddisk-system-symbolic",
        }
    }
}

#[derive(Clone, Debug)]
pub struct UsageEntry {
    pub category: UsageCategory,
    pub bytes: u64,
    pub fraction: f64,
}

#[derive(Clone, Debug)]
pub struct UsageReport {
    pub total_analyzed_bytes: u64,
    pub entries: Vec<UsageEntry>,
}

/// Safe cleanup category.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CleanupKind {
    Trash,
    UserCache,
    Thumbnails,
    TempFiles,
}

impl CleanupKind {
    pub fn title(self) -> &'static str {
        match self {
            Self::Trash => "Trash",
            Self::UserCache => "Cached Files",
            Self::Thumbnails => "Thumbnail Cache",
            Self::TempFiles => "Temporary Files",
        }
    }

    pub fn description(self) -> &'static str {
        match self {
            Self::Trash => "Files moved to the Trash",
            Self::UserCache => "Application cache files in ~/.cache (thumbnails excluded)",
            Self::Thumbnails => "Cached image and video preview thumbnails",
            Self::TempFiles => "Temporary files owned by you in /tmp",
        }
    }
}

#[derive(Clone, Debug)]
pub struct CleanupItem {
    pub kind: CleanupKind,
    pub bytes: u64,
    pub item_count: u64,
}

/// Reads filesystem capacity/used/available via POSIX `statvfs`.
pub fn fs_stats(path: &Path) -> Option<(u64, u64, u64)> {
    let cpath = CString::new(path.to_str()?).ok()?;
    let mut stat = std::mem::MaybeUninit::<StatVfs>::uninit();
    // SAFETY: valid NUL-terminated path and writable StatVfs buffer.
    let rc = unsafe { statvfs(cpath.as_ptr(), stat.as_mut_ptr()) };
    if rc != 0 {
        return None;
    }
    let st = unsafe { stat.assume_init() };
    let frsize = if st.f_frsize > 0 { st.f_frsize } else { st.f_bsize };
    let total = st.f_blocks.saturating_mul(frsize);
    let free = st.f_bfree.saturating_mul(frsize);
    let avail = st.f_bavail.saturating_mul(frsize);
    let used = total.saturating_sub(free);
    Some((total, used, avail))
}

/// Discovers physical partitions/volumes via `lsblk` and enriches mounted ones with `statvfs`.
pub fn discover_volumes() -> Vec<StorageVolume> {
    let out = Command::new("lsblk")
        .args(["-b", "-P", "-o", "NAME,PKNAME,TYPE,SIZE,FSTYPE,MOUNTPOINT,LABEL,MODEL,RM,TRAN,ROTA"])
        .env("LC_ALL", "C")
        .output();

    let mut volumes = match out {
        Ok(o) if o.status.success() => parse_lsblk(&String::from_utf8_lossy(&o.stdout)),
        _ => Vec::new(),
    };

    // Fallback: ensure root filesystem is always represented.
    if !volumes.iter().any(|v| v.mount_point.as_deref() == Some("/")) {
        if let Some((total, used, avail)) = fs_stats(Path::new("/")) {
            volumes.insert(
                0,
                StorageVolume {
                    id: "root".to_owned(),
                    display_name: "System".to_owned(),
                    device_model: "System Drive".to_owned(),
                    mount_point: Some("/".to_owned()),
                    fs_type: String::new(),
                    drive_kind: DriveKind::Unknown,
                    total_bytes: total,
                    used_bytes: used,
                    available_bytes: avail,
                    is_primary: true,
                },
            );
        }
    }

    // Also include GVfs / user-mounted volumes not already listed by mount point.
    let mut seen_mounts: HashSet<String> = volumes
        .iter()
        .filter_map(|v| v.mount_point.clone())
        .collect();
    let monitor = gio::VolumeMonitor::get();
    for mount in monitor.mounts() {
        let root = mount.root();
        let Some(mp) = root.path().and_then(|p| p.to_str().map(str::to_owned)) else {
            continue;
        };
        if seen_mounts.contains(&mp) || mp.starts_with("/proc") || mp.starts_with("/sys") {
            continue;
        }
        let Some((total, used, avail)) = fs_stats(Path::new(&mp)) else {
            continue;
        };
        if total == 0 {
            continue;
        }
        seen_mounts.insert(mp.clone());
        let name = mount.name().to_string();
        volumes.push(StorageVolume {
            id: format!("gio:{mp}"),
            display_name: name.clone(),
            device_model: name,
            mount_point: Some(mp),
            fs_type: String::new(),
            drive_kind: DriveKind::Removable,
            total_bytes: total,
            used_bytes: used,
            available_bytes: avail,
            is_primary: false,
        });
    }

    volumes.sort_by(|a, b| {
        b.is_primary
            .cmp(&a.is_primary)
            .then_with(|| b.is_mounted().cmp(&a.is_mounted()))
            .then_with(|| a.display_name.cmp(&b.display_name))
    });
    volumes
}

pub fn parse_lsblk(output: &str) -> Vec<StorageVolume> {
    struct RawDisk {
        model: String,
        kind: DriveKind,
    }

    let mut disks: BTreeMap<String, RawDisk> = BTreeMap::new();
    let mut rows: Vec<BTreeMap<String, String>> = Vec::new();
    let mut parents_with_children: HashSet<String> = HashSet::new();

    for line in output.lines() {
        let map = parse_kv_line(line);
        if map.is_empty() {
            continue;
        }
        let dtype = map.get("TYPE").map(String::as_str).unwrap_or("");
        let name = map.get("NAME").cloned().unwrap_or_default();
        let pkname = map.get("PKNAME").cloned().unwrap_or_default();
        if !pkname.is_empty() {
            parents_with_children.insert(pkname);
        }
        if dtype == "disk" {
            let tran = map.get("TRAN").map(String::as_str).unwrap_or("");
            let rm = map.get("RM").map(String::as_str).unwrap_or("0") == "1";
            let rota = map.get("ROTA").map(String::as_str).unwrap_or("0") == "1";
            let kind = if tran.eq_ignore_ascii_case("usb") {
                DriveKind::Usb
            } else if rm {
                DriveKind::Removable
            } else if rota {
                DriveKind::Hdd
            } else {
                DriveKind::Ssd
            };
            let model = map.get("MODEL").cloned().unwrap_or_default();
            disks.insert(name, RawDisk { model, kind });
        }
        rows.push(map);
    }

    let mut volumes = Vec::new();
    for map in rows {
        let dtype = map.get("TYPE").map(String::as_str).unwrap_or("");
        let name = map.get("NAME").cloned().unwrap_or_default();
        let mount_raw = map.get("MOUNTPOINT").cloned().unwrap_or_default();

        // Skip loop/rom/swap and skip whole disks that already expose partitions.
        if dtype == "loop" || dtype == "rom" || mount_raw == "[SWAP]" {
            continue;
        }
        if dtype == "disk" && parents_with_children.contains(&name) {
            continue;
        }
        if dtype != "part" && dtype != "disk" && dtype != "lvm" && dtype != "crypt" {
            continue;
        }

        let pkname = map.get("PKNAME").cloned().unwrap_or_default();
        let parent = disks.get(&pkname).or_else(|| disks.get(&name));
        let drive_kind = parent.map_or(DriveKind::Unknown, |d| d.kind);
        let device_model = parent
            .map(|d| d.model.clone())
            .filter(|m| !m.is_empty())
            .unwrap_or_else(|| name.clone());

        let label = map.get("LABEL").cloned().unwrap_or_default();
        let fs_type = map.get("FSTYPE").cloned().unwrap_or_default();
        let size_bytes = map
            .get("SIZE")
            .and_then(|s| s.parse::<u64>().ok())
            .unwrap_or(0);

        let mount_point = (!mount_raw.is_empty()).then_some(mount_raw.clone());
        let is_primary = mount_raw == "/";

        let (total_bytes, used_bytes, available_bytes) = if let Some(ref mp) = mount_point {
            fs_stats(Path::new(mp)).unwrap_or((size_bytes, 0, size_bytes))
        } else {
            (size_bytes, 0, 0)
        };

        // Ignore tiny unmounted/BIOS boot partitions under 16 MB unless mounted.
        if mount_point.is_none() && total_bytes < 16 * 1024 * 1024 {
            continue;
        }

        let display_name = if is_primary {
            if label.is_empty() {
                "System".to_owned()
            } else {
                label
            }
        } else if !label.is_empty() {
            label
        } else if let Some(ref mp) = mount_point {
            Path::new(mp)
                .file_name()
                .and_then(|s| s.to_str())
                .filter(|s| !s.is_empty())
                .unwrap_or(mp)
                .to_owned()
        } else {
            device_model.clone()
        };

        volumes.push(StorageVolume {
            id: name,
            display_name,
            device_model,
            mount_point,
            fs_type,
            drive_kind,
            total_bytes,
            used_bytes,
            available_bytes,
            is_primary,
        });
    }

    volumes
}

fn parse_kv_line(line: &str) -> BTreeMap<String, String> {
    let mut map = BTreeMap::new();
    let mut rest = line.trim();
    while !rest.is_empty() {
        let Some(eq) = rest.find('=') else {
            break;
        };
        let key = rest[..eq].trim().to_owned();
        rest = &rest[eq + 1..];
        let val = if let Some(after_q) = rest.strip_prefix('"') {
            let mut value = String::new();
            let mut chars = after_q.chars();
            let mut consumed = 0;
            while let Some(ch) = chars.next() {
                consumed += ch.len_utf8();
                if ch == '\\' {
                    if let Some(esc) = chars.next() {
                        consumed += esc.len_utf8();
                        value.push(esc);
                    }
                } else if ch == '"' {
                    break;
                } else {
                    value.push(ch);
                }
            }
            rest = after_q[consumed..].trim_start();
            value
        } else {
            let end = rest.find(' ').unwrap_or(rest.len());
            let v = rest[..end].to_owned();
            rest = rest[end..].trim_start();
            v
        };
        map.insert(key, val);
    }
    map
}

/// Analyzes accessible home directories and compares with primary volume used space.
/// Blocking: run on a background thread.
pub fn analyze_usage(primary_used_bytes: u64) -> UsageReport {
    let home = glib::home_dir();
    let xdg_dir = |user_dir: glib::UserDirectory, fallback: &str| {
        glib::user_special_dir(user_dir).unwrap_or_else(|| home.join(fallback))
    };

    let docs = xdg_dir(glib::UserDirectory::Documents, "Documents");
    let downloads = xdg_dir(glib::UserDirectory::Downloads, "Downloads");
    let pictures = xdg_dir(glib::UserDirectory::Pictures, "Pictures");
    let videos = xdg_dir(glib::UserDirectory::Videos, "Videos");
    let music = xdg_dir(glib::UserDirectory::Music, "Music");

    let doc_bytes = dir_size(&docs);
    let dl_bytes = dir_size(&downloads);
    let pic_bytes = dir_size(&pictures);
    let vid_bytes = dir_size(&videos);
    let mus_bytes = dir_size(&music);

    let known_home: HashSet<PathBuf> = [docs, downloads, pictures, videos, music]
        .into_iter()
        .collect();

    let mut other_bytes = 0u64;
    if let Ok(entries) = std::fs::read_dir(&home) {
        for entry in entries.flatten() {
            let p = entry.path();
            if known_home.contains(&p) {
                continue;
            }
            other_bytes = other_bytes.saturating_add(path_size(&p));
        }
    }

    let app_bytes = dir_size(Path::new("/usr"))
        .saturating_add(dir_size(Path::new("/opt")));

    let user_total = doc_bytes
        .saturating_add(dl_bytes)
        .saturating_add(pic_bytes)
        .saturating_add(vid_bytes)
        .saturating_add(mus_bytes)
        .saturating_add(other_bytes)
        .saturating_add(app_bytes);

    let system_bytes = primary_used_bytes.saturating_sub(user_total);
    let total = user_total.saturating_add(system_bytes).max(1);

    let raw = [
        (UsageCategory::Applications, app_bytes),
        (UsageCategory::Documents, doc_bytes),
        (UsageCategory::Downloads, dl_bytes),
        (UsageCategory::Pictures, pic_bytes),
        (UsageCategory::Videos, vid_bytes),
        (UsageCategory::Music, mus_bytes),
        (UsageCategory::Other, other_bytes),
        (UsageCategory::System, system_bytes),
    ];

    let entries = raw
        .into_iter()
        .map(|(category, bytes)| UsageEntry {
            category,
            bytes,
            fraction: (bytes as f64 / total as f64).clamp(0.0, 1.0),
        })
        .collect();

    UsageReport {
        total_analyzed_bytes: user_total.saturating_add(system_bytes),
        entries,
    }
}

/// Inspects safe cleanup candidates (Trash, cache, thumbnails, user temp files).
/// Blocking: run on a background thread.
pub fn scan_cleanup() -> Vec<CleanupItem> {
    let home = glib::home_dir();
    let trash_dir = home.join(".local/share/Trash/files");
    let cache_dir = home.join(".cache");
    let thumbs_dir = cache_dir.join("thumbnails");

    let (trash_bytes, trash_count) = dir_size_and_count(&trash_dir);
    let (thumb_bytes, thumb_count) = dir_size_and_count(&thumbs_dir);
    let (cache_total, cache_count) = dir_size_and_count(&cache_dir);
    let cache_bytes = cache_total.saturating_sub(thumb_bytes);
    let (tmp_bytes, tmp_count) = user_temp_size_and_count();

    vec![
        CleanupItem {
            kind: CleanupKind::Trash,
            bytes: trash_bytes,
            item_count: trash_count,
        },
        CleanupItem {
            kind: CleanupKind::Thumbnails,
            bytes: thumb_bytes,
            item_count: thumb_count,
        },
        CleanupItem {
            kind: CleanupKind::UserCache,
            bytes: cache_bytes,
            item_count: cache_count.saturating_sub(thumb_count),
        },
        CleanupItem {
            kind: CleanupKind::TempFiles,
            bytes: tmp_bytes,
            item_count: tmp_count,
        },
    ]
}

/// Cleans only the explicitly selected category. Returns freed bytes estimate or error.
pub fn clean_category(kind: CleanupKind) -> Result<(), String> {
    let home = glib::home_dir();
    match kind {
        CleanupKind::Trash => empty_trash(),
        CleanupKind::Thumbnails => clear_dir_contents(&home.join(".cache/thumbnails")),
        CleanupKind::UserCache => clear_cache_except_thumbnails(&home.join(".cache")),
        CleanupKind::TempFiles => clear_user_temp_files(),
    }
}

fn empty_trash() -> Result<(), String> {
    let trash = glib::home_dir().join(".local/share/Trash");
    let files = trash.join("files");
    let info = trash.join("info");
    if files.is_dir() {
        clear_dir_contents(&files)?;
    }
    if info.is_dir() {
        clear_dir_contents(&info)?;
    }
    Ok(())
}

fn clear_dir_contents(dir: &Path) -> Result<(), String> {
    if !dir.is_dir() {
        return Ok(());
    }
    let entries = std::fs::read_dir(dir)
        .map_err(|e| format!("Could not read {}: {e}", dir.display()))?;
    for entry in entries.flatten() {
        let path = entry.path();
        let res = if path.is_dir() && !path.is_symlink() {
            std::fs::remove_dir_all(&path)
        } else {
            std::fs::remove_file(&path)
        };
        if let Err(e) = res {
            // Skip busy/permission-denied files while reporting real failures.
            if e.kind() != std::io::ErrorKind::PermissionDenied {
                return Err(format!("Could not remove {}: {e}", path.display()));
            }
        }
    }
    Ok(())
}

fn clear_cache_except_thumbnails(cache_dir: &Path) -> Result<(), String> {
    if !cache_dir.is_dir() {
        return Ok(());
    }
    let thumbs = cache_dir.join("thumbnails");
    let entries = std::fs::read_dir(cache_dir)
        .map_err(|e| format!("Could not read cache directory: {e}"))?;
    for entry in entries.flatten() {
        let path = entry.path();
        if path == thumbs {
            continue;
        }
        let _ = if path.is_dir() && !path.is_symlink() {
            std::fs::remove_dir_all(&path)
        } else {
            std::fs::remove_file(&path)
        };
    }
    Ok(())
}

fn user_temp_size_and_count() -> (u64, u64) {
    let mut bytes = 0u64;
    let mut count = 0u64;
    let uid = current_uid();
    let Ok(entries) = std::fs::read_dir("/tmp") else {
        return (0, 0);
    };
    for entry in entries.flatten() {
        let path = entry.path();
        let Ok(meta) = std::fs::symlink_metadata(&path) else {
            continue;
        };
        use std::os::unix::fs::MetadataExt;
        if meta.uid() != uid {
            continue;
        }
        count += 1;
        bytes = bytes.saturating_add(path_size(&path));
    }
    (bytes, count)
}

fn clear_user_temp_files() -> Result<(), String> {
    let uid = current_uid();
    let Ok(entries) = std::fs::read_dir("/tmp") else {
        return Ok(());
    };
    for entry in entries.flatten() {
        let path = entry.path();
        let Ok(meta) = std::fs::symlink_metadata(&path) else {
            continue;
        };
        use std::os::unix::fs::MetadataExt;
        if meta.uid() != uid {
            continue;
        }
        let _ = if path.is_dir() && !path.is_symlink() {
            std::fs::remove_dir_all(&path)
        } else {
            std::fs::remove_file(&path)
        };
    }
    Ok(())
}

fn current_uid() -> u32 {
    extern "C" {
        fn getuid() -> u32;
    }
    unsafe { getuid() }
}

fn path_size(path: &Path) -> u64 {
    let Ok(meta) = std::fs::symlink_metadata(path) else {
        return 0;
    };
    if meta.is_symlink() {
        0
    } else if meta.is_file() {
        meta.len()
    } else if meta.is_dir() {
        dir_size(path)
    } else {
        0
    }
}

fn dir_size(dir: &Path) -> u64 {
    let mut total = 0u64;
    let Ok(entries) = std::fs::read_dir(dir) else {
        return 0;
    };
    for entry in entries.flatten() {
        let path = entry.path();
        let Ok(meta) = std::fs::symlink_metadata(&path) else {
            continue;
        };
        if meta.is_symlink() {
            continue;
        }
        if meta.is_file() {
            total = total.saturating_add(meta.len());
        } else if meta.is_dir() {
            total = total.saturating_add(dir_size(&path));
        }
    }
    total
}

fn dir_size_and_count(dir: &Path) -> (u64, u64) {
    let mut bytes = 0u64;
    let mut count = 0u64;
    let Ok(entries) = std::fs::read_dir(dir) else {
        return (0, 0);
    };
    for entry in entries.flatten() {
        let path = entry.path();
        count += 1;
        bytes = bytes.saturating_add(path_size(&path));
    }
    (bytes, count)
}

/// Formats byte counts using SI/decimal units (KB, MB, GB, TB).
pub fn format_bytes(bytes: u64) -> String {
    const KB: f64 = 1000.0;
    const MB: f64 = KB * 1000.0;
    const GB: f64 = MB * 1000.0;
    const TB: f64 = GB * 1000.0;
    let b = bytes as f64;
    if b >= TB {
        format!("{:.1} TB", b / TB)
    } else if b >= GB {
        format!("{:.1} GB", b / GB)
    } else if b >= MB {
        format!("{:.1} MB", b / MB)
    } else if b >= KB {
        format!("{:.1} KB", b / KB)
    } else {
        format!("{bytes} B")
    }
}

/// Watches GIO VolumeMonitor mount/unmount and drive connect/disconnect events.
pub fn watch_storage_changes(on_change: std::rc::Rc<dyn Fn()>) -> Vec<Box<dyn std::any::Any>> {
    let monitor = gio::VolumeMonitor::get();
    let c1 = on_change.clone();
    let h1 = monitor.connect_mount_added(move |_, _| c1());
    let c2 = on_change.clone();
    let h2 = monitor.connect_mount_removed(move |_, _| c2());
    let c3 = on_change.clone();
    let h3 = monitor.connect_volume_added(move |_, _| c3());
    let c4 = on_change;
    let h4 = monitor.connect_volume_removed(move |_, _| c4());
    vec![
        Box::new((monitor.clone(), h1)),
        Box::new((monitor.clone(), h2)),
        Box::new((monitor.clone(), h3)),
        Box::new((monitor, h4)),
    ]
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn formats_bytes_with_units() {
        assert_eq!(format_bytes(500), "500 B");
        assert_eq!(format_bytes(1500), "1.5 KB");
        assert_eq!(format_bytes(512_000_000_000), "512.0 GB");
        assert_eq!(format_bytes(2_000_000_000_000), "2.0 TB");
    }

    #[test]
    fn parses_lsblk_and_skips_parent_disk_with_partitions() {
        let sample = "\
NAME=\"sda\" PKNAME=\"\" TYPE=\"disk\" SIZE=\"120000000000\" FSTYPE=\"\" MOUNTPOINT=\"\" LABEL=\"\" MODEL=\"KINGSTON SSD\" RM=\"0\" TRAN=\"sata\" ROTA=\"0\"
NAME=\"sda1\" PKNAME=\"sda\" TYPE=\"part\" SIZE=\"110000000000\" FSTYPE=\"ext4\" MOUNTPOINT=\"/\" LABEL=\"\" MODEL=\"\" RM=\"0\" TRAN=\"\" ROTA=\"0\"
NAME=\"sdb\" PKNAME=\"\" TYPE=\"disk\" SIZE=\"32000000000\" FSTYPE=\"\" MOUNTPOINT=\"\" LABEL=\"USB\" MODEL=\"SanDisk\" RM=\"1\" TRAN=\"usb\" ROTA=\"0\"
";
        let vols = parse_lsblk(sample);
        assert_eq!(vols.len(), 2);
        assert!(vols.iter().any(|v| v.id == "sda1" && v.is_primary && v.drive_kind == DriveKind::Ssd));
        assert!(vols.iter().any(|v| v.id == "sdb" && v.drive_kind == DriveKind::Usb && !v.is_mounted()));
    }
}
