mod app;
mod appearance_config;
mod cache;
#[path = "mod.rs"]
mod pages;
mod input_config;
mod widgets;
mod x11_keyboard;
mod xkb_registry;

fn main() {
    // Privileged locale generation (started through pkexec) never opens a window.
    if let Some(code) = pages::run_locale_helper() {
        std::process::exit(code);
    }
    app::run();
}
