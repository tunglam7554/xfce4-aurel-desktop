//! Advanced settings: a launcher for the native XFCE settings applications.

mod advanced_page;
mod settings_app;
mod settings_discovery;
mod settings_launcher;
mod settings_metadata;

pub use advanced_page::build;
pub use settings_launcher::{find_executable, launch_program};
