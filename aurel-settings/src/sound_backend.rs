//! Backend-agnostic audio state, device types, and backend interface.
//!
//! Keeps PulseAudio / PipeWire implementation details out of `sound.rs`.

use std::rc::Rc;

/// Active audio server type detected on the system.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum BackendKind {
    PipeWire,
    PulseAudio,
    Unavailable,
}

#[allow(dead_code)]
impl BackendKind {
    pub fn label(self) -> &'static str {
        match self {
            Self::PipeWire => "PipeWire",
            Self::PulseAudio => "PulseAudio",
            Self::Unavailable => "Unavailable",
        }
    }
}

/// High-level device category derived from port type, icon name, or properties.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DeviceKind {
    Speakers,
    Headphones,
    Headset,
    Hdmi,
    Usb,
    Bluetooth,
    LineOut,
    Microphone,
    Webcam,
    Unknown,
}

impl DeviceKind {
    pub fn label(self) -> &'static str {
        match self {
            Self::Speakers => "Speakers",
            Self::Headphones => "Headphones",
            Self::Headset => "Headset",
            Self::Hdmi => "HDMI / DisplayPort",
            Self::Usb => "USB Audio",
            Self::Bluetooth => "Bluetooth",
            Self::LineOut => "Line Out",
            Self::Microphone => "Microphone",
            Self::Webcam => "Webcam Microphone",
            Self::Unknown => "",
        }
    }

    pub fn symbolic_icon(self, is_input: bool) -> &'static str {
        match self {
            Self::Speakers => "audio-speakers-symbolic",
            Self::Headphones => "audio-headphones-symbolic",
            Self::Headset => "audio-headset-symbolic",
            Self::Hdmi => "video-display-symbolic",
            Self::Usb => "audio-card-symbolic",
            Self::Bluetooth => "bluetooth-symbolic",
            Self::LineOut => "audio-card-symbolic",
            Self::Microphone | Self::Webcam => "audio-input-microphone-symbolic",
            Self::Unknown => {
                if is_input {
                    "audio-input-microphone-symbolic"
                } else {
                    "audio-speakers-symbolic"
                }
            }
        }
    }
}

/// Jack / connection availability status reported by the audio server.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Availability {
    Available,
    Unavailable,
    Unknown,
}

impl Availability {
    pub fn label(self) -> &'static str {
        match self {
            Self::Available => "Connected",
            Self::Unavailable => "Unplugged",
            Self::Unknown => "Available",
        }
    }
}

/// A sink (output) or source (input) device (including port-level entries).
#[derive(Clone, Debug)]
#[allow(dead_code)]
pub struct AudioDevice {
    /// Stable identifier (e.g. `sink_name::port_name` or `sink_name`).
    pub id: String,
    pub index: u32,
    pub name: String,
    pub port_name: Option<String>,
    pub monitor_source_name: Option<String>,
    pub description: String,
    pub card_index: Option<u32>,
    pub kind: DeviceKind,
    pub availability: Availability,
    pub is_default: bool,
    pub volume_percent: u32,
    pub max_volume_percent: u32,
    pub supports_volume: bool,
    pub supports_mute: bool,
    pub muted: bool,
    pub supports_balance: bool,
    /// Left (-1.0) .. Center (0.0) .. Right (+1.0).
    pub balance: f32,
}

impl AudioDevice {
    pub fn subtitle(&self) -> String {
        let kind = self.kind.label();
        let avail = self.availability.label();
        if kind.is_empty() {
            avail.to_owned()
        } else if self.availability == Availability::Unknown {
            kind.to_owned()
        } else {
            format!("{kind} · {avail}")
        }
    }
}

/// A selectable hardware profile on an audio card.
#[derive(Clone, Debug)]
pub struct CardProfile {
    pub name: String,
    pub description: String,
    pub available: bool,
}

/// An audio card (e.g. onboard HDA, USB DAC, Bluetooth device).
#[derive(Clone, Debug)]
#[allow(dead_code)]
pub struct AudioCard {
    pub index: u32,
    pub name: String,
    pub active_profile: Option<String>,
    pub profiles: Vec<CardProfile>,
}

/// Alert / system-sound stream volume (separate from media playback when supported).
#[derive(Clone, Copy, Debug, Default)]
pub struct AlertVolumeState {
    pub supported: bool,
    pub volume_percent: u32,
    pub muted: bool,
}

/// Complete snapshot of the audio subsystem state.
#[derive(Clone, Debug)]
#[allow(dead_code)]
pub struct AudioSnapshot {
    pub backend: BackendKind,
    pub server_name: String,
    pub outputs: Vec<AudioDevice>,
    pub inputs: Vec<AudioDevice>,
    pub cards: Vec<AudioCard>,
    pub alert: AlertVolumeState,
    pub error: Option<String>,
}

impl Default for AudioSnapshot {
    fn default() -> Self {
        Self {
            backend: BackendKind::Unavailable,
            server_name: String::new(),
            outputs: Vec::new(),
            inputs: Vec::new(),
            cards: Vec::new(),
            alert: AlertVolumeState::default(),
            error: None,
        }
    }
}

/// Common interface for audio backends (PipeWire-Pulse / PulseAudio).
#[allow(dead_code)]
pub trait AudioBackend {
    fn connect(&self, on_update: Rc<dyn Fn(AudioSnapshot)>);
    fn set_error_handler(&self, on_error: Rc<dyn Fn(String)>);
    fn reconnect(&self);
    fn set_default_output(&self, name: &str);
    fn set_output_volume(&self, name: &str, percent: u32);
    fn set_output_mute(&self, name: &str, muted: bool);
    fn set_output_balance(&self, name: &str, balance: f32);
    fn set_card_profile(&self, card_index: u32, profile_name: &str);
    fn start_output_test(&self, sink_name: &str, on_finished: Rc<dyn Fn(Option<String>)>);
    fn stop_output_test(&self);
    fn is_output_test_playing(&self) -> bool;
    fn start_output_monitor(
        &self,
        monitor_source: &str,
        on_level: Rc<dyn Fn(f32)>,
        on_error: Rc<dyn Fn(String)>,
    );
    fn stop_output_monitor(&self);
    fn set_default_input(&self, name: &str);
    fn set_input_volume(&self, name: &str, percent: u32);
    fn set_input_mute(&self, name: &str, muted: bool);
    fn set_alert_volume(&self, percent: u32, muted: bool);
    fn start_input_monitor(
        &self,
        source_name: &str,
        on_level: Rc<dyn Fn(f32)>,
        on_error: Rc<dyn Fn(String)>,
    );
    fn stop_input_monitor(&self);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn device_subtitle_formats_kind_and_availability() {
        let mut dev = AudioDevice {
            id: "alsa_output.pci".into(),
            index: 1,
            name: "alsa_output.pci".into(),
            port_name: None,
            monitor_source_name: None,
            description: "Built-in Audio".into(),
            card_index: Some(0),
            kind: DeviceKind::Headphones,
            availability: Availability::Available,
            is_default: true,
            volume_percent: 50,
            max_volume_percent: 100,
            supports_volume: true,
            supports_mute: true,
            muted: false,
            supports_balance: true,
            balance: 0.0,
        };
        assert_eq!(dev.subtitle(), "Headphones · Connected");

        dev.availability = Availability::Unknown;
        assert_eq!(dev.subtitle(), "Headphones");

        dev.kind = DeviceKind::Unknown;
        dev.availability = Availability::Unavailable;
        assert_eq!(dev.subtitle(), "Unplugged");
    }
}
