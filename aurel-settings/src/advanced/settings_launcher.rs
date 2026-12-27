//! Starts external settings applications directly, never through a shell.

use super::settings_app::SettingsApp;
use std::ffi::OsStr;
use std::os::unix::fs::PermissionsExt;
use std::path::{Path, PathBuf};
use std::process::{Command, ExitStatus, Stdio};
use std::time::{Duration, Instant};

/// How long a new process is watched for an immediate failure.
const STARTUP_WINDOW: Duration = Duration::from_millis(1500);

pub enum LaunchError {
    /// The executable disappeared after discovery.
    Unavailable,
    Failed(String),
}

/// Resolves a program name against `path`, or checks an absolute path.
pub fn find_executable(program: &str, path: &OsStr) -> Option<PathBuf> {
    let is_executable = |file: &Path| {
        file.metadata()
            .is_ok_and(|m| m.is_file() && m.permissions().mode() & 0o111 != 0)
    };
    if program.contains('/') {
        let file = PathBuf::from(program);
        return (file.is_absolute() && is_executable(&file)).then_some(file);
    }
    std::env::split_paths(path)
        .filter(|dir| dir.is_absolute())
        .map(|dir| dir.join(program))
        .find(|file| is_executable(file))
}

/// Launches `app` in its own window. Blocks for up to `STARTUP_WINDOW`, so call
/// it from a worker thread.
pub fn launch(app: &SettingsApp) -> Result<(), LaunchError> {
    launch_program(&app.program, &app.args)
}

/// Same, for a program and arguments.
pub fn launch_program(program: &str, args: &[String]) -> Result<(), LaunchError> {
    let path = std::env::var_os("PATH").unwrap_or_default();
    let executable = find_executable(program, &path).ok_or(LaunchError::Unavailable)?;
    let mut child = Command::new(executable)
        .args(args)
        .stdin(Stdio::null())
        .spawn()
        .map_err(|error| LaunchError::Failed(error.to_string()))?;

    let started = Instant::now();
    while started.elapsed() < STARTUP_WINDOW {
        match child.try_wait() {
            // A clean early exit is normal: single-instance tools hand over and quit.
            Ok(Some(status)) => return check(status),
            Ok(None) => std::thread::sleep(Duration::from_millis(50)),
            Err(error) => return Err(LaunchError::Failed(error.to_string())),
        }
    }
    // Still running. Reap it when it closes so that no zombie is left behind.
    std::thread::spawn(move || {
        let _ = child.wait();
    });
    Ok(())
}

fn check(status: ExitStatus) -> Result<(), LaunchError> {
    if status.success() {
        Ok(())
    } else {
        Err(LaunchError::Failed(format!(
            "The application stopped during startup ({status})."
        )))
    }
}
