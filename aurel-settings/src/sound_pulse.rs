//! PulseAudio / PipeWire-Pulse backend using `libpulse` and `libpulse-mainloop-glib`.
//!
//! Runs all callbacks on the GTK/GLib main loop via `pa_glib_mainloop_new(NULL)`,
//! so there is no cross-thread locking or polling.

use crate::pages::sound_backend::{
    AlertVolumeState, AudioBackend, AudioCard, AudioDevice, AudioSnapshot, Availability,
    BackendKind, CardProfile, DeviceKind,
};
use gtk::gio;
use gtk::glib;
use gtk::prelude::*;
use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::ffi::{c_char, c_float, c_int, c_uint, c_void, CStr, CString};
use std::rc::Rc;

const PA_CHANNELS_MAX: usize = 32;
const PA_INVALID_INDEX: u32 = u32::MAX;
const PA_VOLUME_NORM: u32 = 0x10000;

const PA_CONTEXT_READY: c_int = 4;
const PA_CONTEXT_FAILED: c_int = 5;
const PA_CONTEXT_TERMINATED: c_int = 6;

const PA_STREAM_READY: c_int = 2;
const PA_STREAM_FAILED: c_int = 3;

const PA_STREAM_PEAK_DETECT: c_uint = 0x0800;
const PA_STREAM_ADJUST_LATENCY: c_uint = 0x2000;
const PA_STREAM_DONT_INHIBIT_AUTO_SUSPEND: c_uint = 0x8000;

const PA_SUBSCRIPTION_MASK_SINK: c_uint = 0x0001;
const PA_SUBSCRIPTION_MASK_SOURCE: c_uint = 0x0002;
const PA_SUBSCRIPTION_MASK_SERVER: c_uint = 0x0080;
const PA_SUBSCRIPTION_MASK_CARD: c_uint = 0x0200;

const PA_PORT_AVAILABLE_NO: c_int = 1;
const PA_PORT_AVAILABLE_YES: c_int = 2;

const PA_SINK_DECIBEL_VOLUME: c_uint = 0x0020;

const PA_UPDATE_REPLACE: c_int = 2;

#[cfg(target_endian = "little")]
const PA_SAMPLE_FLOAT32NE: c_int = 5;
#[cfg(target_endian = "big")]
const PA_SAMPLE_FLOAT32NE: c_int = 6;

#[repr(C)]
#[derive(Clone, Copy)]
struct PaSampleSpec {
    format: c_int,
    rate: u32,
    channels: u8,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct PaChannelMap {
    channels: u8,
    map: [c_int; PA_CHANNELS_MAX],
}

#[repr(C)]
#[derive(Clone, Copy)]
struct PaCVolume {
    channels: u8,
    values: [u32; PA_CHANNELS_MAX],
}

#[repr(C)]
struct PaBufferAttr {
    maxlength: u32,
    tlength: u32,
    prebuf: u32,
    minreq: u32,
    fragsize: u32,
}

#[repr(C)]
struct PaPortInfo {
    name: *const c_char,
    description: *const c_char,
    priority: u32,
    available: c_int,
    availability_group: *const c_char,
    port_type: u32,
}

#[repr(C)]
struct PaSinkInfo {
    name: *const c_char,
    index: u32,
    description: *const c_char,
    sample_spec: PaSampleSpec,
    channel_map: PaChannelMap,
    owner_module: u32,
    volume: PaCVolume,
    mute: c_int,
    monitor_source: u32,
    monitor_source_name: *const c_char,
    latency: u64,
    driver: *const c_char,
    flags: c_uint,
    proplist: *mut c_void,
    configured_latency: u64,
    base_volume: u32,
    state: c_int,
    n_volume_steps: u32,
    card: u32,
    n_ports: u32,
    ports: *const *const PaPortInfo,
    active_port: *const PaPortInfo,
    n_formats: u8,
    formats: *const *const c_void,
}

#[repr(C)]
struct PaSourceInfo {
    name: *const c_char,
    index: u32,
    description: *const c_char,
    sample_spec: PaSampleSpec,
    channel_map: PaChannelMap,
    owner_module: u32,
    volume: PaCVolume,
    mute: c_int,
    monitor_of_sink: u32,
    monitor_of_sink_name: *const c_char,
    latency: u64,
    driver: *const c_char,
    flags: c_uint,
    proplist: *mut c_void,
    configured_latency: u64,
    base_volume: u32,
    state: c_int,
    n_volume_steps: u32,
    card: u32,
    n_ports: u32,
    ports: *const *const PaPortInfo,
    active_port: *const PaPortInfo,
    n_formats: u8,
    formats: *const *const c_void,
}

#[repr(C)]
struct PaCardProfileInfo2 {
    name: *const c_char,
    description: *const c_char,
    n_sinks: u32,
    n_sources: u32,
    priority: u32,
    available: c_int,
}

#[repr(C)]
struct PaCardInfo {
    index: u32,
    name: *const c_char,
    owner_module: u32,
    driver: *const c_char,
    n_profiles: u32,
    profiles: *const c_void,
    active_profile: *const c_void,
    proplist: *mut c_void,
    n_ports: u32,
    ports: *const *const c_void,
    profiles2: *const *const PaCardProfileInfo2,
    active_profile2: *const PaCardProfileInfo2,
}

#[repr(C)]
struct PaServerInfo {
    user_name: *const c_char,
    host_name: *const c_char,
    server_version: *const c_char,
    server_name: *const c_char,
    sample_spec: PaSampleSpec,
    default_sink_name: *const c_char,
    default_source_name: *const c_char,
    cookie: u32,
    channel_map: PaChannelMap,
}

#[repr(C)]
struct PaExtStreamRestoreInfo {
    name: *const c_char,
    channel_map: PaChannelMap,
    volume: PaCVolume,
    device: *const c_char,
    mute: c_int,
}

#[repr(C)]
struct PaSinkInputInfo {
    index: u32,
    name: *const c_char,
    owner_module: u32,
    client: u32,
    sink: u32,
    sample_spec: PaSampleSpec,
    channel_map: PaChannelMap,
    volume: PaCVolume,
    buffer_usec: u64,
    sink_usec: u64,
    resample_method: *const c_char,
    driver: *const c_char,
    mute: c_int,
    proplist: *mut c_void,
    corked: c_int,
    has_volume: c_int,
    volume_writable: c_int,
    format: *const c_void,
}

#[link(name = "pulse-mainloop-glib")]
extern "C" {
    fn pa_glib_mainloop_new(c: *mut c_void) -> *mut c_void;
    fn pa_glib_mainloop_free(g: *mut c_void);
    fn pa_glib_mainloop_get_api(g: *mut c_void) -> *mut c_void;
}

#[link(name = "pulse")]
extern "C" {
    fn pa_context_new(mainloop: *mut c_void, name: *const c_char) -> *mut c_void;
    fn pa_context_unref(c: *mut c_void);
    fn pa_context_connect(
        c: *mut c_void,
        server: *const c_char,
        flags: c_int,
        api: *const c_void,
    ) -> c_int;
    fn pa_context_disconnect(c: *mut c_void);
    fn pa_context_get_state(c: *mut c_void) -> c_int;
    fn pa_context_errno(c: *mut c_void) -> c_int;
    fn pa_strerror(error: c_int) -> *const c_char;
    fn pa_context_set_state_callback(
        c: *mut c_void,
        cb: extern "C" fn(*mut c_void, *mut c_void),
        userdata: *mut c_void,
    );
    fn pa_context_set_subscribe_callback(
        c: *mut c_void,
        cb: extern "C" fn(*mut c_void, c_uint, u32, *mut c_void),
        userdata: *mut c_void,
    );
    fn pa_context_subscribe(
        c: *mut c_void,
        m: c_uint,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;

    fn pa_operation_unref(o: *mut c_void);

    fn pa_context_get_server_info(
        c: *mut c_void,
        cb: extern "C" fn(*mut c_void, *const PaServerInfo, *mut c_void),
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_context_get_sink_info_list(
        c: *mut c_void,
        cb: extern "C" fn(*mut c_void, *const PaSinkInfo, c_int, *mut c_void),
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_context_get_source_info_list(
        c: *mut c_void,
        cb: extern "C" fn(*mut c_void, *const PaSourceInfo, c_int, *mut c_void),
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_context_get_card_info_list(
        c: *mut c_void,
        cb: extern "C" fn(*mut c_void, *const PaCardInfo, c_int, *mut c_void),
        userdata: *mut c_void,
    ) -> *mut c_void;

    fn pa_context_set_default_sink(
        c: *mut c_void,
        name: *const c_char,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_context_set_sink_port_by_name(
        c: *mut c_void,
        name: *const c_char,
        port: *const c_char,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_context_get_sink_input_info_list(
        c: *mut c_void,
        cb: extern "C" fn(*mut c_void, *const PaSinkInputInfo, c_int, *mut c_void),
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_context_move_sink_input_by_index(
        c: *mut c_void,
        idx: u32,
        sink_idx: u32,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_context_set_sink_volume_by_name(
        c: *mut c_void,
        name: *const c_char,
        volume: *const PaCVolume,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_context_set_sink_mute_by_name(
        c: *mut c_void,
        name: *const c_char,
        mute: c_int,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;

    fn pa_context_set_default_source(
        c: *mut c_void,
        name: *const c_char,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_context_set_source_port_by_name(
        c: *mut c_void,
        name: *const c_char,
        port: *const c_char,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_context_set_source_volume_by_name(
        c: *mut c_void,
        name: *const c_char,
        volume: *const PaCVolume,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_context_set_source_mute_by_name(
        c: *mut c_void,
        name: *const c_char,
        mute: c_int,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;

    fn pa_context_set_card_profile_by_index(
        c: *mut c_void,
        idx: u32,
        profile: *const c_char,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;

    fn pa_proplist_gets(p: *mut c_void, key: *const c_char) -> *const c_char;
    fn pa_proplist_new() -> *mut c_void;
    fn pa_proplist_free(p: *mut c_void);
    fn pa_proplist_sets(p: *mut c_void, key: *const c_char, value: *const c_char) -> c_int;

    fn pa_cvolume_avg(a: *const PaCVolume) -> u32;
    fn pa_cvolume_set(a: *mut PaCVolume, channels: c_uint, v: u32) -> *mut PaCVolume;
    fn pa_cvolume_valid(v: *const PaCVolume) -> c_int;
    fn pa_channel_map_can_balance(map: *const PaChannelMap) -> c_int;
    fn pa_cvolume_get_balance(v: *const PaCVolume, map: *const PaChannelMap) -> c_float;
    fn pa_cvolume_set_balance(
        v: *mut PaCVolume,
        map: *const PaChannelMap,
        new_balance: c_float,
    ) -> *mut PaCVolume;
    fn pa_channel_map_init_mono(m: *mut PaChannelMap) -> *mut PaChannelMap;

    fn pa_ext_stream_restore_test(
        c: *mut c_void,
        cb: extern "C" fn(*mut c_void, u32, *mut c_void),
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_ext_stream_restore_read(
        c: *mut c_void,
        cb: extern "C" fn(*mut c_void, *const PaExtStreamRestoreInfo, c_int, *mut c_void),
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_ext_stream_restore_write(
        c: *mut c_void,
        mode: c_int,
        data: *const PaExtStreamRestoreInfo,
        n: c_uint,
        apply_immediately: c_int,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_ext_stream_restore_subscribe(
        c: *mut c_void,
        enable: c_int,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_ext_stream_restore_set_subscribe_cb(
        c: *mut c_void,
        cb: extern "C" fn(*mut c_void, *mut c_void),
        userdata: *mut c_void,
    );

    fn pa_stream_new(
        c: *mut c_void,
        name: *const c_char,
        ss: *const PaSampleSpec,
        map: *const PaChannelMap,
    ) -> *mut c_void;
    fn pa_stream_new_with_proplist(
        c: *mut c_void,
        name: *const c_char,
        ss: *const PaSampleSpec,
        map: *const PaChannelMap,
        p: *mut c_void,
    ) -> *mut c_void;
    fn pa_stream_unref(p: *mut c_void);
    fn pa_stream_connect_playback(
        s: *mut c_void,
        dev: *const c_char,
        attr: *const PaBufferAttr,
        flags: c_uint,
        volume: *const PaCVolume,
        sync_stream: *mut c_void,
    ) -> c_int;
    fn pa_stream_connect_record(
        s: *mut c_void,
        dev: *const c_char,
        attr: *const PaBufferAttr,
        flags: c_uint,
    ) -> c_int;
    fn pa_stream_disconnect(s: *mut c_void) -> c_int;
    fn pa_stream_get_state(p: *mut c_void) -> c_int;
    fn pa_stream_set_state_callback(
        s: *mut c_void,
        cb: extern "C" fn(*mut c_void, *mut c_void),
        userdata: *mut c_void,
    );
    fn pa_stream_set_read_callback(
        p: *mut c_void,
        cb: extern "C" fn(*mut c_void, usize, *mut c_void),
        userdata: *mut c_void,
    );
    fn pa_stream_set_write_callback(
        p: *mut c_void,
        cb: Option<extern "C" fn(*mut c_void, usize, *mut c_void)>,
        userdata: *mut c_void,
    );
    fn pa_stream_write(
        p: *mut c_void,
        data: *const c_void,
        nbytes: usize,
        free_cb: Option<extern "C" fn(*mut c_void)>,
        offset: i64,
        seek: c_int,
    ) -> c_int;
    fn pa_stream_drain(
        s: *mut c_void,
        cb: Option<extern "C" fn(*mut c_void, c_int, *mut c_void)>,
        userdata: *mut c_void,
    ) -> *mut c_void;
    fn pa_stream_peek(p: *mut c_void, data: *mut *const c_void, nbytes: *mut usize) -> c_int;
    fn pa_stream_drop(p: *mut c_void) -> c_int;
}

const EVENT_ROLE_STREAM: &str = "sink-input-by-media-role:event";

#[derive(Clone, Copy)]
struct VolumeEntry {
    volume: PaCVolume,
    channel_map: PaChannelMap,
}

struct PendingRefresh {
    generation: u32,
    remaining: u8,
    server_name: String,
    backend: BackendKind,
    default_sink: String,
    default_source: String,
    active_ports: HashMap<String, String>,
    active_source_ports: HashMap<String, String>,
    outputs: Vec<AudioDevice>,
    inputs: Vec<AudioDevice>,
    cards: Vec<AudioCard>,
    alert: AlertVolumeState,
}

struct SwitchRequest {
    inner: Rc<PulseInner>,
    sink_index: u32,
    sink_name: String,
}

struct InputSwitchRequest {
    inner: Rc<PulseInner>,
    source_name: String,
}

struct MonitorSession {
    stream: *mut c_void,
    on_level: Rc<dyn Fn(f32)>,
    on_error: Rc<dyn Fn(String)>,
}

struct TestSession {
    inner: Rc<PulseInner>,
    stream: *mut c_void,
    samples: Vec<f32>,
    byte_offset: usize,
    draining: bool,
    on_finished: Rc<dyn Fn(Option<String>)>,
}

struct PulseInner {
    mainloop: *mut c_void,
    api: *mut c_void,
    context: Cell<*mut c_void>,
    on_update: RefCell<Option<Rc<dyn Fn(AudioSnapshot)>>>,
    on_error: RefCell<Option<Rc<dyn Fn(String)>>>,
    refresh_queued: Cell<bool>,
    refresh_gen: Cell<u32>,
    pending: RefCell<Option<PendingRefresh>>,
    last_outputs: RefCell<Vec<AudioDevice>>,
    last_inputs: RefCell<Vec<AudioDevice>>,
    switching_output: Cell<bool>,
    switching_input: Cell<bool>,
    sink_volumes: RefCell<HashMap<String, VolumeEntry>>,
    source_volumes: RefCell<HashMap<String, VolumeEntry>>,
    stream_restore_supported: Cell<bool>,
    alert_entry: RefCell<Option<(PaChannelMap, PaCVolume, Option<String>, bool)>>,
    monitor: RefCell<Option<*mut MonitorSession>>,
    output_monitor: RefCell<Option<*mut MonitorSession>>,
    output_test: RefCell<Option<*mut TestSession>>,
}

impl Drop for PulseInner {
    fn drop(&mut self) {
        let ctx = self.context.replace(std::ptr::null_mut());
        if !ctx.is_null() {
            unsafe {
                pa_context_disconnect(ctx);
                pa_context_unref(ctx);
            }
        }
        if !self.mainloop.is_null() {
            unsafe {
                pa_glib_mainloop_free(self.mainloop);
            }
        }
    }
}

/// PulseAudio / PipeWire-Pulse backend.
#[derive(Clone)]
pub struct PulseBackend {
    inner: Rc<PulseInner>,
}

impl PulseBackend {
    pub fn new() -> Self {
        // SAFETY: NULL uses the default GMainContext on the GTK main thread.
        let mainloop = unsafe { pa_glib_mainloop_new(std::ptr::null_mut()) };
        let api = unsafe { pa_glib_mainloop_get_api(mainloop) };
        Self {
            inner: Rc::new(PulseInner {
                mainloop,
                api,
                context: Cell::new(std::ptr::null_mut()),
                on_update: RefCell::new(None),
                on_error: RefCell::new(None),
                refresh_queued: Cell::new(false),
                refresh_gen: Cell::new(0),
                pending: RefCell::new(None),
                last_outputs: RefCell::new(Vec::new()),
                last_inputs: RefCell::new(Vec::new()),
                switching_output: Cell::new(false),
                switching_input: Cell::new(false),
                sink_volumes: RefCell::new(HashMap::new()),
                source_volumes: RefCell::new(HashMap::new()),
                stream_restore_supported: Cell::new(false),
                alert_entry: RefCell::new(None),
                monitor: RefCell::new(None),
                output_monitor: RefCell::new(None),
                output_test: RefCell::new(None),
            }),
        }
    }

    fn start_context(&self) {
        self.stop_input_monitor();
        self.stop_output_monitor();
        self.stop_output_test();
        let old = self.inner.context.replace(std::ptr::null_mut());
        if !old.is_null() {
            // SAFETY: old is a valid pa_context owned by PulseInner.
            unsafe {
                pa_context_disconnect(old);
                pa_context_unref(old);
            }
        }
        let app_name = CString::new("Aurel Settings").expect("static string");
        // SAFETY: api is valid for the lifetime of mainloop.
        let ctx = unsafe { pa_context_new(self.inner.api, app_name.as_ptr()) };
        if ctx.is_null() {
            self.emit_error("Failed to create audio context.");
            return;
        }
        self.inner.context.set(ctx);
        let ptr = Rc::into_raw(self.inner.clone()) as *mut c_void;
        // SAFETY: ctx is valid; state callback runs on the GLib main loop.
        unsafe {
            pa_context_set_state_callback(ctx, on_context_state, ptr);
            if pa_context_connect(ctx, std::ptr::null(), 0, std::ptr::null()) < 0 {
                let err = pa_strerror(pa_context_errno(ctx));
                let msg = cstr_to_string(err);
                self.emit_error(&format!("Could not connect to audio service: {msg}"));
            }
        }
    }

    fn emit_error(&self, msg: &str) {
        if let Some(cb) = self.inner.on_update.borrow().as_ref() {
            cb(AudioSnapshot {
                backend: BackendKind::Unavailable,
                error: Some(msg.to_owned()),
                ..AudioSnapshot::default()
            });
        }
    }
}

impl AudioBackend for PulseBackend {
    fn connect(&self, on_update: Rc<dyn Fn(AudioSnapshot)>) {
        *self.inner.on_update.borrow_mut() = Some(on_update);
        self.start_context();
    }

    fn set_error_handler(&self, on_error: Rc<dyn Fn(String)>) {
        *self.inner.on_error.borrow_mut() = Some(on_error);
    }

    fn reconnect(&self) {
        self.start_context();
    }

    fn set_default_output(&self, device_id: &str) {
        let ctx = self.inner.context.get();
        if ctx.is_null() {
            emit_backend_error(&self.inner, "Audio backend is not connected.");
            return;
        }
        if self.inner.switching_output.replace(true) {
            return;
        }
        let target = self
            .inner
            .last_outputs
            .borrow()
            .iter()
            .find(|d| d.id == device_id || d.name == device_id)
            .cloned();

        let Some(target) = target else {
            self.inner.switching_output.set(false);
            emit_backend_error(&self.inner, "Selected output device is no longer available.");
            schedule_refresh(&self.inner);
            return;
        };
        if target.availability == Availability::Unavailable {
            self.inner.switching_output.set(false);
            emit_backend_error(&self.inner, "Selected output device is unplugged or unavailable.");
            schedule_refresh(&self.inner);
            return;
        }

        // Safety timeout so `switching_output` never stays locked if the daemon stalls.
        let inner_timeout = self.inner.clone();
        glib::timeout_add_local_once(std::time::Duration::from_secs(3), move || {
            inner_timeout.switching_output.set(false);
        });

        let req = Box::into_raw(Box::new(SwitchRequest {
            inner: self.inner.clone(),
            sink_index: target.index,
            sink_name: target.name.clone(),
        }));

        if let Some(ref port) = target.port_name {
            let (Ok(csink), Ok(cport)) = (CString::new(target.name.as_str()), CString::new(port.as_str())) else {
                unsafe { drop(Box::from_raw(req)); }
                self.inner.switching_output.set(false);
                emit_backend_error(&self.inner, "Invalid output device or port identifier.");
                return;
            };
            unsafe {
                unref_op(pa_context_set_sink_port_by_name(
                    ctx,
                    csink.as_ptr(),
                    cport.as_ptr(),
                    Some(on_port_switch_done),
                    req as *mut c_void,
                ));
            }
        } else {
            set_default_sink_step(ctx, req);
        }
    }

    fn set_output_volume(&self, name: &str, percent: u32) {
        let ctx = self.inner.context.get();
        if ctx.is_null() {
            return;
        }
        let Some(mut entry) = self.inner.sink_volumes.borrow().get(name).copied() else {
            return;
        };
        let balance = if unsafe { pa_channel_map_can_balance(&entry.channel_map) } != 0 {
            unsafe { pa_cvolume_get_balance(&entry.volume, &entry.channel_map) }
        } else {
            0.0
        };
        let pa_vol = percent_to_pa(percent);
        // SAFETY: entry.volume and entry.channel_map are valid structs.
        unsafe {
            pa_cvolume_set(&mut entry.volume, u32::from(entry.volume.channels), pa_vol);
            if pa_channel_map_can_balance(&entry.channel_map) != 0 && balance.abs() > 0.001 {
                pa_cvolume_set_balance(&mut entry.volume, &entry.channel_map, balance);
            }
        }
        self.inner.sink_volumes.borrow_mut().insert(name.to_owned(), entry);
        if let Ok(cname) = CString::new(name) {
            unsafe {
                unref_op(pa_context_set_sink_volume_by_name(
                    ctx,
                    cname.as_ptr(),
                    &entry.volume,
                    None,
                    std::ptr::null_mut(),
                ));
            }
        }
    }

    fn set_output_mute(&self, name: &str, muted: bool) {
        let ctx = self.inner.context.get();
        if ctx.is_null() {
            return;
        }
        if let Ok(cname) = CString::new(name) {
            unsafe {
                unref_op(pa_context_set_sink_mute_by_name(
                    ctx,
                    cname.as_ptr(),
                    i32::from(muted),
                    None,
                    std::ptr::null_mut(),
                ));
            }
        }
    }

    fn set_output_balance(&self, name: &str, balance: f32) {
        let ctx = self.inner.context.get();
        if ctx.is_null() {
            return;
        }
        let Some(mut entry) = self.inner.sink_volumes.borrow().get(name).copied() else {
            return;
        };
        // SAFETY: entry.volume and entry.channel_map are valid.
        unsafe {
            if pa_channel_map_can_balance(&entry.channel_map) == 0 {
                return;
            }
            pa_cvolume_set_balance(
                &mut entry.volume,
                &entry.channel_map,
                balance.clamp(-1.0, 1.0),
            );
        }
        self.inner.sink_volumes.borrow_mut().insert(name.to_owned(), entry);
        if let Ok(cname) = CString::new(name) {
            unsafe {
                unref_op(pa_context_set_sink_volume_by_name(
                    ctx,
                    cname.as_ptr(),
                    &entry.volume,
                    None,
                    std::ptr::null_mut(),
                ));
            }
        }
    }

    fn set_card_profile(&self, card_index: u32, profile_name: &str) {
        let ctx = self.inner.context.get();
        if ctx.is_null() {
            return;
        }
        if let Ok(cprof) = CString::new(profile_name) {
            let ptr = Rc::into_raw(self.inner.clone()) as *mut c_void;
            unsafe {
                unref_op(pa_context_set_card_profile_by_index(
                    ctx,
                    card_index,
                    cprof.as_ptr(),
                    Some(on_profile_result),
                    ptr,
                ));
            }
        }
    }

    fn start_output_test(&self, sink_name: &str, on_finished: Rc<dyn Fn(Option<String>)>) {
        self.stop_output_test();
        let ctx = self.inner.context.get();
        if ctx.is_null() {
            on_finished(Some("Audio backend is not connected.".to_owned()));
            return;
        }

        let ss = PaSampleSpec {
            format: PA_SAMPLE_FLOAT32NE,
            rate: 44100,
            channels: 2,
        };
        let props = unsafe { pa_proplist_new() };
        if !props.is_null() {
            if let (Ok(k1), Ok(v1), Ok(k2), Ok(v2)) = (
                CString::new("media.role"),
                CString::new("test"),
                CString::new("media.name"),
                CString::new("Output Test"),
            ) {
                unsafe {
                    pa_proplist_sets(props, k1.as_ptr(), v1.as_ptr());
                    pa_proplist_sets(props, k2.as_ptr(), v2.as_ptr());
                }
            }
        }
        let stream_name = CString::new("Aurel Output Test").expect("static string");
        let stream = unsafe {
            let s = pa_stream_new_with_proplist(
                ctx,
                stream_name.as_ptr(),
                &ss,
                std::ptr::null(),
                props,
            );
            if !props.is_null() {
                pa_proplist_free(props);
            }
            s
        };
        if stream.is_null() {
            on_finished(Some("Could not create test playback stream.".to_owned()));
            return;
        }

        let samples = generate_test_tone(44100);
        let session = Box::into_raw(Box::new(TestSession {
            inner: self.inner.clone(),
            stream,
            samples,
            byte_offset: 0,
            draining: false,
            on_finished: on_finished.clone(),
        }));
        *self.inner.output_test.borrow_mut() = Some(session);

        let Ok(csink) = CString::new(sink_name) else {
            self.stop_output_test();
            on_finished(Some("Invalid output device name.".to_owned()));
            return;
        };
        unsafe {
            pa_stream_set_state_callback(stream, on_test_stream_state, session as *mut c_void);
            pa_stream_set_write_callback(stream, Some(on_test_write), session as *mut c_void);
            if pa_stream_connect_playback(
                stream,
                csink.as_ptr(),
                std::ptr::null(),
                0,
                std::ptr::null(),
                std::ptr::null_mut(),
            ) < 0
            {
                self.stop_output_test();
                on_finished(Some("Could not route test tone to selected device.".to_owned()));
            }
        }
    }

    fn stop_output_test(&self) {
        if let Some(session_ptr) = self.inner.output_test.borrow_mut().take() {
            unsafe {
                let session = Box::from_raw(session_ptr);
                pa_stream_set_write_callback(session.stream, None, std::ptr::null_mut());
                pa_stream_disconnect(session.stream);
                pa_stream_unref(session.stream);
            }
        }
    }

    fn is_output_test_playing(&self) -> bool {
        self.inner.output_test.borrow().is_some()
    }

    fn start_output_monitor(
        &self,
        monitor_source: &str,
        on_level: Rc<dyn Fn(f32)>,
        on_error: Rc<dyn Fn(String)>,
    ) {
        self.stop_output_monitor();
        start_level_stream(
            self.inner.context.get(),
            &self.inner.output_monitor,
            "Aurel Output Level",
            monitor_source,
            on_level,
            on_error,
        );
    }

    fn stop_output_monitor(&self) {
        stop_level_stream(&self.inner.output_monitor);
    }

    fn set_default_input(&self, device_id: &str) {
        let ctx = self.inner.context.get();
        if ctx.is_null() {
            emit_backend_error(&self.inner, "Audio backend is not connected.");
            return;
        }
        if self.inner.switching_input.replace(true) {
            return;
        }
        let target = self
            .inner
            .last_inputs
            .borrow()
            .iter()
            .find(|d| d.id == device_id || d.name == device_id)
            .cloned();

        let Some(target) = target else {
            self.inner.switching_input.set(false);
            emit_backend_error(&self.inner, "Selected input device is no longer available.");
            schedule_refresh(&self.inner);
            return;
        };
        if target.availability == Availability::Unavailable {
            self.inner.switching_input.set(false);
            emit_backend_error(&self.inner, "Selected input device is unplugged or unavailable.");
            schedule_refresh(&self.inner);
            return;
        }

        let inner_timeout = self.inner.clone();
        glib::timeout_add_local_once(std::time::Duration::from_secs(3), move || {
            inner_timeout.switching_input.set(false);
        });

        let req = Box::into_raw(Box::new(InputSwitchRequest {
            inner: self.inner.clone(),
            source_name: target.name.clone(),
        }));

        if let Some(ref port) = target.port_name {
            let (Ok(csrc), Ok(cport)) =
                (CString::new(target.name.as_str()), CString::new(port.as_str()))
            else {
                unsafe {
                    drop(Box::from_raw(req));
                }
                self.inner.switching_input.set(false);
                emit_backend_error(&self.inner, "Invalid input device or port identifier.");
                return;
            };
            unsafe {
                unref_op(pa_context_set_source_port_by_name(
                    ctx,
                    csrc.as_ptr(),
                    cport.as_ptr(),
                    Some(on_source_port_switch_done),
                    req as *mut c_void,
                ));
            }
        } else {
            set_default_source_step(ctx, req);
        }
    }

    fn set_input_volume(&self, name: &str, percent: u32) {
        let ctx = self.inner.context.get();
        if ctx.is_null() {
            return;
        }
        let Some(mut entry) = self.inner.source_volumes.borrow().get(name).copied() else {
            return;
        };
        let pa_vol = percent_to_pa(percent);
        unsafe {
            pa_cvolume_set(&mut entry.volume, u32::from(entry.volume.channels), pa_vol);
        }
        self.inner.source_volumes.borrow_mut().insert(name.to_owned(), entry);
        if let Ok(cname) = CString::new(name) {
            unsafe {
                unref_op(pa_context_set_source_volume_by_name(
                    ctx,
                    cname.as_ptr(),
                    &entry.volume,
                    None,
                    std::ptr::null_mut(),
                ));
            }
        }
    }

    fn set_input_mute(&self, name: &str, muted: bool) {
        let ctx = self.inner.context.get();
        if ctx.is_null() {
            return;
        }
        if let Ok(cname) = CString::new(name) {
            unsafe {
                unref_op(pa_context_set_source_mute_by_name(
                    ctx,
                    cname.as_ptr(),
                    i32::from(muted),
                    None,
                    std::ptr::null_mut(),
                ));
            }
        }
    }

    fn set_alert_volume(&self, percent: u32, muted: bool) {
        let ctx = self.inner.context.get();
        if ctx.is_null() || !self.inner.stream_restore_supported.get() {
            return;
        }
        let (mut map, mut vol, device) = match self.inner.alert_entry.borrow().as_ref() {
            Some((m, v, d, _)) => (*m, *v, d.clone()),
            None => {
                let mut m = PaChannelMap {
                    channels: 1,
                    map: [0; PA_CHANNELS_MAX],
                };
                unsafe {
                    pa_channel_map_init_mono(&mut m);
                }
                let mut v = PaCVolume {
                    channels: 1,
                    values: [PA_VOLUME_NORM; PA_CHANNELS_MAX],
                };
                unsafe {
                    pa_cvolume_set(&mut v, 1, percent_to_pa(percent));
                }
                (m, v, None)
            }
        };
        unsafe {
            if pa_cvolume_valid(&vol) == 0 || vol.channels == 0 {
                pa_channel_map_init_mono(&mut map);
                pa_cvolume_set(&mut vol, 1, percent_to_pa(percent));
            } else {
                pa_cvolume_set(&mut vol, u32::from(vol.channels), percent_to_pa(percent));
            }
        }
        *self.inner.alert_entry.borrow_mut() = Some((map, vol, device.clone(), muted));

        let Ok(cname) = CString::new(EVENT_ROLE_STREAM) else {
            return;
        };
        let cdevice = device.and_then(|d| CString::new(d).ok());
        let info = PaExtStreamRestoreInfo {
            name: cname.as_ptr(),
            channel_map: map,
            volume: vol,
            device: cdevice.as_ref().map_or(std::ptr::null(), |s| s.as_ptr()),
            mute: i32::from(muted),
        };
        unsafe {
            unref_op(pa_ext_stream_restore_write(
                ctx,
                PA_UPDATE_REPLACE,
                &info,
                1,
                1,
                None,
                std::ptr::null_mut(),
            ));
        }
    }

    fn start_input_monitor(
        &self,
        source_name: &str,
        on_level: Rc<dyn Fn(f32)>,
        on_error: Rc<dyn Fn(String)>,
    ) {
        self.stop_input_monitor();
        start_level_stream(
            self.inner.context.get(),
            &self.inner.monitor,
            "Aurel Input Level",
            source_name,
            on_level,
            on_error,
        );
    }

    fn stop_input_monitor(&self) {
        stop_level_stream(&self.inner.monitor);
    }
}

fn schedule_refresh(inner: &Rc<PulseInner>) {
    if inner.refresh_queued.replace(true) {
        return;
    }
    let inner_ref = inner.clone();
    glib::timeout_add_local_once(std::time::Duration::from_millis(35), move || {
        inner_ref.refresh_queued.set(false);
        run_refresh(&inner_ref);
    });
}

fn run_refresh(inner: &Rc<PulseInner>) {
    let ctx = inner.context.get();
    if ctx.is_null() || unsafe { pa_context_get_state(ctx) } != PA_CONTEXT_READY {
        return;
    }
    let gen = inner.refresh_gen.get().wrapping_add(1);
    inner.refresh_gen.set(gen);

    let remaining = if inner.stream_restore_supported.get() { 5 } else { 4 };
    *inner.pending.borrow_mut() = Some(PendingRefresh {
        generation: gen,
        remaining,
        server_name: String::new(),
        backend: BackendKind::PulseAudio,
        default_sink: String::new(),
        default_source: String::new(),
        active_ports: HashMap::new(),
        active_source_ports: HashMap::new(),
        outputs: Vec::new(),
        inputs: Vec::new(),
        cards: Vec::new(),
        alert: AlertVolumeState {
            supported: inner.stream_restore_supported.get(),
            volume_percent: 100,
            muted: false,
        },
    });

    let ud = || Rc::into_raw(inner.clone()) as *mut c_void;
    unsafe {
        unref_op(pa_context_get_server_info(ctx, on_server_info, ud()));
        unref_op(pa_context_get_sink_info_list(ctx, on_sink_info, ud()));
        unref_op(pa_context_get_source_info_list(ctx, on_source_info, ud()));
        unref_op(pa_context_get_card_info_list(ctx, on_card_info, ud()));
        if inner.stream_restore_supported.get() {
            unref_op(pa_ext_stream_restore_read(ctx, on_stream_restore_read, ud()));
        }
    }
}

fn finish_part(inner: &Rc<PulseInner>) {
    let done = {
        let mut slot = inner.pending.borrow_mut();
        let Some(p) = slot.as_mut() else {
            return;
        };
        if p.generation != inner.refresh_gen.get() {
            return;
        }
        p.remaining = p.remaining.saturating_sub(1);
        p.remaining == 0
    };
    if !done {
        return;
    }
    let Some(mut p) = inner.pending.borrow_mut().take() else {
        return;
    };

    // Mark defaults and automatically select a fallback if the default device disappeared.
    let mut has_default_out = false;
    for dev in &mut p.outputs {
        let port_matches = match (&dev.port_name, p.active_ports.get(&dev.name)) {
            (Some(dp), Some(ap)) => dp == ap,
            (None, _) => true,
            _ => false,
        };
        if dev.name == p.default_sink && port_matches && dev.availability != Availability::Unavailable {
            dev.is_default = true;
            has_default_out = true;
        }
    }
    if !has_default_out && !p.outputs.is_empty() {
        if let Some(best) = best_fallback_device(&p.outputs).cloned() {
            for dev in &mut p.outputs {
                dev.is_default = dev.id == best.id;
            }
            let ctx = inner.context.get();
            if !ctx.is_null() {
                if let (Some(ref port), Ok(csink)) = (&best.port_name, CString::new(best.name.as_str())) {
                    if let Ok(cport) = CString::new(port.as_str()) {
                        unsafe {
                            unref_op(pa_context_set_sink_port_by_name(
                                ctx,
                                csink.as_ptr(),
                                cport.as_ptr(),
                                None,
                                std::ptr::null_mut(),
                            ));
                        }
                    }
                }
                if let Ok(cname) = CString::new(best.name) {
                    unsafe {
                        unref_op(pa_context_set_default_sink(ctx, cname.as_ptr(), None, std::ptr::null_mut()));
                    }
                }
            }
        }
    }
    *inner.last_outputs.borrow_mut() = p.outputs.clone();

    let mut has_default_in = false;
    for dev in &mut p.inputs {
        let port_matches = match (&dev.port_name, p.active_source_ports.get(&dev.name)) {
            (Some(dp), Some(ap)) => dp == ap,
            (None, _) => true,
            _ => false,
        };
        if dev.name == p.default_source && port_matches && dev.availability != Availability::Unavailable {
            dev.is_default = true;
            has_default_in = true;
        }
    }
    if !has_default_in && !p.inputs.is_empty() {
        if let Some(best) = best_fallback_device(&p.inputs).cloned() {
            for dev in &mut p.inputs {
                dev.is_default = dev.id == best.id;
            }
            let ctx = inner.context.get();
            if !ctx.is_null() {
                if let (Some(ref port), Ok(csrc)) =
                    (&best.port_name, CString::new(best.name.as_str()))
                {
                    if let Ok(cport) = CString::new(port.as_str()) {
                        unsafe {
                            unref_op(pa_context_set_source_port_by_name(
                                ctx,
                                csrc.as_ptr(),
                                cport.as_ptr(),
                                None,
                                std::ptr::null_mut(),
                            ));
                        }
                    }
                }
                if let Ok(cname) = CString::new(best.name) {
                    unsafe {
                        unref_op(pa_context_set_default_source(ctx, cname.as_ptr(), None, std::ptr::null_mut()));
                    }
                }
            }
        }
    }
    *inner.last_inputs.borrow_mut() = p.inputs.clone();

    let snapshot = AudioSnapshot {
        backend: p.backend,
        server_name: p.server_name,
        outputs: p.outputs,
        inputs: p.inputs,
        cards: p.cards,
        alert: p.alert,
        error: None,
    };
    if let Some(cb) = inner.on_update.borrow().as_ref() {
        cb(snapshot);
    }
}

fn best_fallback_device(devices: &[AudioDevice]) -> Option<&AudioDevice> {
    devices
        .iter()
        .find(|d| d.availability == Availability::Available)
        .or_else(|| devices.iter().find(|d| d.availability != Availability::Unavailable))
        .or_else(|| devices.first())
}

extern "C" fn on_context_state(ctx: *mut c_void, userdata: *mut c_void) {
    let inner = unsafe { Rc::from_raw(userdata as *const PulseInner) };
    let inner_clone = inner.clone();
    std::mem::forget(inner);

    if inner_clone.context.get() != ctx {
        return;
    }

    let state = unsafe { pa_context_get_state(ctx) };
    match state {
        PA_CONTEXT_READY => {
            let mask = PA_SUBSCRIPTION_MASK_SINK
                | PA_SUBSCRIPTION_MASK_SOURCE
                | PA_SUBSCRIPTION_MASK_CARD
                | PA_SUBSCRIPTION_MASK_SERVER;
            let ptr = Rc::into_raw(inner_clone.clone()) as *mut c_void;
            unsafe {
                pa_context_set_subscribe_callback(ctx, on_subscribe_event, ptr);
                unref_op(pa_context_subscribe(ctx, mask, None, std::ptr::null_mut()));
                let test_ptr = Rc::into_raw(inner_clone.clone()) as *mut c_void;
                unref_op(pa_ext_stream_restore_test(ctx, on_stream_restore_test, test_ptr));
            }
            schedule_refresh(&inner_clone);
        }
        PA_CONTEXT_FAILED | PA_CONTEXT_TERMINATED => {
            let msg = unsafe { cstr_to_string(pa_strerror(pa_context_errno(ctx))) };
            if let Some(cb) = inner_clone.on_update.borrow().as_ref() {
                cb(AudioSnapshot {
                    backend: BackendKind::Unavailable,
                    error: Some(format!("Audio service disconnected: {msg}")),
                    ..AudioSnapshot::default()
                });
            }
        }
        _ => {}
    }
}

extern "C" fn on_subscribe_event(
    _ctx: *mut c_void,
    _event_type: c_uint,
    _idx: u32,
    userdata: *mut c_void,
) {
    let inner = unsafe { Rc::from_raw(userdata as *const PulseInner) };
    let inner_clone = inner.clone();
    std::mem::forget(inner);
    schedule_refresh(&inner_clone);
}

extern "C" fn on_stream_restore_test(ctx: *mut c_void, version: u32, userdata: *mut c_void) {
    let inner = unsafe { Rc::from_raw(userdata as *const PulseInner) };
    let supported = version > 0;
    inner.stream_restore_supported.set(supported);
    if supported {
        let ptr = Rc::into_raw(inner.clone()) as *mut c_void;
        unsafe {
            pa_ext_stream_restore_set_subscribe_cb(ctx, on_stream_restore_changed, ptr);
            unref_op(pa_ext_stream_restore_subscribe(ctx, 1, None, std::ptr::null_mut()));
        }
        schedule_refresh(&inner);
    }
}

extern "C" fn on_stream_restore_changed(_ctx: *mut c_void, userdata: *mut c_void) {
    let inner = unsafe { Rc::from_raw(userdata as *const PulseInner) };
    let inner_clone = inner.clone();
    std::mem::forget(inner);
    schedule_refresh(&inner_clone);
}

extern "C" fn on_server_info(
    _ctx: *mut c_void,
    info: *const PaServerInfo,
    userdata: *mut c_void,
) {
    let inner = unsafe { Rc::from_raw(userdata as *const PulseInner) };
    if !info.is_null() {
        let info = unsafe { &*info };
        let server_name = unsafe { cstr_to_string(info.server_name) };
        let backend = if server_name.to_lowercase().contains("pipewire") {
            BackendKind::PipeWire
        } else {
            BackendKind::PulseAudio
        };
        if let Some(p) = inner.pending.borrow_mut().as_mut() {
            p.server_name = server_name;
            p.backend = backend;
            p.default_sink = unsafe { cstr_to_string(info.default_sink_name) };
            p.default_source = unsafe { cstr_to_string(info.default_source_name) };
        }
    }
    finish_part(&inner);
}

extern "C" fn on_sink_info(
    _ctx: *mut c_void,
    info: *const PaSinkInfo,
    eol: c_int,
    userdata: *mut c_void,
) {
    if eol != 0 {
        let inner = unsafe { Rc::from_raw(userdata as *const PulseInner) };
        finish_part(&inner);
        return;
    }
    if info.is_null() {
        return;
    }
    let inner = unsafe { &*(userdata as *const PulseInner) };
    let info = unsafe { &*info };
    let name = unsafe { cstr_to_string(info.name) };
    let description = unsafe { cstr_to_string(info.description) };
    let monitor_source_name = if !info.monitor_source_name.is_null() {
        let m = unsafe { cstr_to_string(info.monitor_source_name) };
        (!m.is_empty()).then_some(m)
    } else {
        None
    };
    let active_port_name = if !info.active_port.is_null() {
        Some(unsafe { cstr_to_string((*info.active_port).name) })
    } else {
        None
    };
    let supports_volume = info.volume.channels > 0 && unsafe { pa_cvolume_valid(&info.volume) } != 0;
    let volume_percent = if supports_volume {
        pa_to_percent(unsafe { pa_cvolume_avg(&info.volume) })
    } else {
        100
    };
    let max_volume_percent = compute_max_volume_percent(info.flags, volume_percent);
    let supports_balance = unsafe { pa_channel_map_can_balance(&info.channel_map) } != 0;
    let balance = if supports_balance && supports_volume {
        unsafe { pa_cvolume_get_balance(&info.volume, &info.channel_map) }.clamp(-1.0, 1.0)
    } else {
        0.0
    };

    inner.sink_volumes.borrow_mut().insert(
        name.clone(),
        VolumeEntry {
            volume: info.volume,
            channel_map: info.channel_map,
        },
    );

    if let Some(p) = inner.pending.borrow_mut().as_mut() {
        if let Some(ap) = active_port_name {
            p.active_ports.insert(name.clone(), ap);
        }
        if info.n_ports > 0 && !info.ports.is_null() {
            for i in 0..info.n_ports as usize {
                let port_ptr = unsafe { *info.ports.add(i) };
                if port_ptr.is_null() {
                    continue;
                }
                let port = unsafe { &*port_ptr };
                let port_name = unsafe { cstr_to_string(port.name) };
                let port_desc = unsafe { cstr_to_string(port.description) };
                let (kind, availability) = classify_device(
                    info.proplist,
                    port_ptr,
                    &name,
                    &description,
                    false,
                );
                if availability == Availability::Unavailable {
                    continue;
                }
                let display_desc = if info.n_ports > 1 && !port_desc.is_empty() {
                    format!("{port_desc} – {description}")
                } else {
                    description.clone()
                };
                p.outputs.push(AudioDevice {
                    id: format!("{name}::{port_name}"),
                    index: info.index,
                    name: name.clone(),
                    port_name: Some(port_name),
                    monitor_source_name: monitor_source_name.clone(),
                    description: display_desc,
                    card_index: (info.card != PA_INVALID_INDEX).then_some(info.card),
                    kind,
                    availability,
                    is_default: false,
                    volume_percent,
                    max_volume_percent,
                    supports_volume,
                    supports_mute: true,
                    muted: info.mute != 0,
                    supports_balance,
                    balance,
                });
            }
        } else {
            let (kind, availability) = classify_device(
                info.proplist,
                info.active_port,
                &name,
                &description,
                false,
            );
            p.outputs.push(AudioDevice {
                id: name.clone(),
                index: info.index,
                name,
                port_name: None,
                monitor_source_name,
                description,
                card_index: (info.card != PA_INVALID_INDEX).then_some(info.card),
                kind,
                availability,
                is_default: false,
                volume_percent,
                max_volume_percent,
                supports_volume,
                supports_mute: true,
                muted: info.mute != 0,
                supports_balance,
                balance,
            });
        }
    }
}

extern "C" fn on_source_info(
    _ctx: *mut c_void,
    info: *const PaSourceInfo,
    eol: c_int,
    userdata: *mut c_void,
) {
    if eol != 0 {
        let inner = unsafe { Rc::from_raw(userdata as *const PulseInner) };
        finish_part(&inner);
        return;
    }
    if info.is_null() {
        return;
    }
    let info = unsafe { &*info };
    // Skip monitor sources (output loopbacks).
    if info.monitor_of_sink != PA_INVALID_INDEX {
        return;
    }
    let inner = unsafe { &*(userdata as *const PulseInner) };
    let name = unsafe { cstr_to_string(info.name) };
    let description = unsafe { cstr_to_string(info.description) };
    let active_port_name = if !info.active_port.is_null() {
        Some(unsafe { cstr_to_string((*info.active_port).name) })
    } else {
        None
    };
    let supports_volume = info.volume.channels > 0 && unsafe { pa_cvolume_valid(&info.volume) } != 0;
    let volume_percent = if supports_volume {
        pa_to_percent(unsafe { pa_cvolume_avg(&info.volume) })
    } else {
        100
    };
    let max_volume_percent = compute_max_volume_percent(info.flags, volume_percent);

    inner.source_volumes.borrow_mut().insert(
        name.clone(),
        VolumeEntry {
            volume: info.volume,
            channel_map: info.channel_map,
        },
    );

    if let Some(p) = inner.pending.borrow_mut().as_mut() {
        if let Some(ap) = active_port_name {
            p.active_source_ports.insert(name.clone(), ap);
        }
        if info.n_ports > 0 && !info.ports.is_null() {
            for i in 0..info.n_ports as usize {
                let port_ptr = unsafe { *info.ports.add(i) };
                if port_ptr.is_null() {
                    continue;
                }
                let port = unsafe { &*port_ptr };
                let port_name = unsafe { cstr_to_string(port.name) };
                let port_desc = unsafe { cstr_to_string(port.description) };
                let (kind, availability) = classify_device(
                    info.proplist,
                    port_ptr,
                    &name,
                    &description,
                    true,
                );
                if availability == Availability::Unavailable {
                    continue;
                }
                let display_desc = if info.n_ports > 1 && !port_desc.is_empty() {
                    format!("{port_desc} – {description}")
                } else {
                    description.clone()
                };
                p.inputs.push(AudioDevice {
                    id: format!("{name}::{port_name}"),
                    index: info.index,
                    name: name.clone(),
                    port_name: Some(port_name),
                    monitor_source_name: None,
                    description: display_desc,
                    card_index: (info.card != PA_INVALID_INDEX).then_some(info.card),
                    kind,
                    availability,
                    is_default: false,
                    volume_percent,
                    max_volume_percent,
                    supports_volume,
                    supports_mute: true,
                    muted: info.mute != 0,
                    supports_balance: false,
                    balance: 0.0,
                });
            }
        } else {
            let (kind, availability) = classify_device(
                info.proplist,
                info.active_port,
                &name,
                &description,
                true,
            );
            p.inputs.push(AudioDevice {
                id: name.clone(),
                index: info.index,
                name,
                port_name: None,
                monitor_source_name: None,
                description,
                card_index: (info.card != PA_INVALID_INDEX).then_some(info.card),
                kind,
                availability,
                is_default: false,
                volume_percent,
                max_volume_percent,
                supports_volume,
                supports_mute: true,
                muted: info.mute != 0,
                supports_balance: false,
                balance: 0.0,
            });
        }
    }
}

extern "C" fn on_card_info(
    _ctx: *mut c_void,
    info: *const PaCardInfo,
    eol: c_int,
    userdata: *mut c_void,
) {
    if eol != 0 {
        let inner = unsafe { Rc::from_raw(userdata as *const PulseInner) };
        finish_part(&inner);
        return;
    }
    if info.is_null() {
        return;
    }
    let inner = unsafe { &*(userdata as *const PulseInner) };
    let info = unsafe { &*info };
    let name = unsafe { cstr_to_string(info.name) };
    let active_profile = if !info.active_profile2.is_null() {
        let prof = unsafe { &*info.active_profile2 };
        Some(unsafe { cstr_to_string(prof.name) })
    } else {
        None
    };

    let mut profiles = Vec::new();
    if !info.profiles2.is_null() {
        let mut ptr = info.profiles2;
        loop {
            let prof_ptr = unsafe { *ptr };
            if prof_ptr.is_null() {
                break;
            }
            let prof = unsafe { &*prof_ptr };
            let prof_name = unsafe { cstr_to_string(prof.name) };
            let prof_desc = unsafe { cstr_to_string(prof.description) };
            if prof_name != "off" {
                profiles.push(CardProfile {
                    name: prof_name,
                    description: prof_desc,
                    available: prof.available != 0,
                });
            }
            ptr = unsafe { ptr.add(1) };
        }
    }

    if let Some(p) = inner.pending.borrow_mut().as_mut() {
        p.cards.push(AudioCard {
            index: info.index,
            name,
            active_profile,
            profiles,
        });
    }
}

extern "C" fn on_stream_restore_read(
    _ctx: *mut c_void,
    info: *const PaExtStreamRestoreInfo,
    eol: c_int,
    userdata: *mut c_void,
) {
    if eol != 0 {
        let inner = unsafe { Rc::from_raw(userdata as *const PulseInner) };
        finish_part(&inner);
        return;
    }
    if info.is_null() {
        return;
    }
    let info = unsafe { &*info };
    let name = unsafe { cstr_to_string(info.name) };
    if name != EVENT_ROLE_STREAM {
        return;
    }
    let inner = unsafe { &*(userdata as *const PulseInner) };
    let device = if info.device.is_null() {
        None
    } else {
        Some(unsafe { cstr_to_string(info.device) })
    };
    let muted = info.mute != 0;
    let percent = if info.volume.channels > 0 && unsafe { pa_cvolume_valid(&info.volume) } != 0 {
        pa_to_percent(unsafe { pa_cvolume_avg(&info.volume) })
    } else {
        100
    };
    *inner.alert_entry.borrow_mut() = Some((info.channel_map, info.volume, device, muted));
    if let Some(p) = inner.pending.borrow_mut().as_mut() {
        p.alert = AlertVolumeState {
            supported: true,
            volume_percent: percent,
            muted,
        };
    }
}

fn start_level_stream(
    ctx: *mut c_void,
    slot: &RefCell<Option<*mut MonitorSession>>,
    stream_title: &str,
    source_name: &str,
    on_level: Rc<dyn Fn(f32)>,
    on_error: Rc<dyn Fn(String)>,
) {
    stop_level_stream(slot);
    if ctx.is_null() {
        on_error("Audio backend is not connected.".to_owned());
        return;
    }
    let ss = PaSampleSpec {
        format: PA_SAMPLE_FLOAT32NE,
        rate: 25,
        channels: 1,
    };
    let name = CString::new(stream_title).unwrap_or_else(|_| CString::new("Level").unwrap());
    let stream = unsafe { pa_stream_new(ctx, name.as_ptr(), &ss, std::ptr::null()) };
    if stream.is_null() {
        on_error("Could not create audio level monitoring stream.".to_owned());
        return;
    }
    let session = Box::into_raw(Box::new(MonitorSession {
        stream,
        on_level,
        on_error: on_error.clone(),
    }));
    *slot.borrow_mut() = Some(session);

    let attr = PaBufferAttr {
        maxlength: u32::MAX,
        tlength: u32::MAX,
        prebuf: u32::MAX,
        minreq: u32::MAX,
        fragsize: std::mem::size_of::<f32>() as u32,
    };
    let flags =
        PA_STREAM_PEAK_DETECT | PA_STREAM_ADJUST_LATENCY | PA_STREAM_DONT_INHIBIT_AUTO_SUSPEND;
    let Ok(cdev) = CString::new(source_name) else {
        stop_level_stream(slot);
        return;
    };
    unsafe {
        pa_stream_set_state_callback(stream, on_stream_state, session as *mut c_void);
        pa_stream_set_read_callback(stream, on_stream_read, session as *mut c_void);
        if pa_stream_connect_record(stream, cdev.as_ptr(), &attr, flags) < 0 {
            stop_level_stream(slot);
            on_error("Could not start audio level monitoring.".to_owned());
        }
    }
}

fn stop_level_stream(slot: &RefCell<Option<*mut MonitorSession>>) {
    if let Some(session_ptr) = slot.borrow_mut().take() {
        unsafe {
            let session = Box::from_raw(session_ptr);
            pa_stream_disconnect(session.stream);
            pa_stream_unref(session.stream);
        }
    }
}

extern "C" fn on_stream_state(stream: *mut c_void, userdata: *mut c_void) {
    if userdata.is_null() {
        return;
    }
    let session = unsafe { &*(userdata as *const MonitorSession) };
    let state = unsafe { pa_stream_get_state(stream) };
    if state == PA_STREAM_FAILED {
        (session.on_error)("Microphone monitoring stream failed.".to_owned());
    }
}

extern "C" fn on_stream_read(stream: *mut c_void, _nbytes: usize, userdata: *mut c_void) {
    if userdata.is_null() {
        return;
    }
    let session = unsafe { &*(userdata as *const MonitorSession) };
    if unsafe { pa_stream_get_state(stream) } != PA_STREAM_READY {
        return;
    }
    let mut data: *const c_void = std::ptr::null();
    let mut length: usize = 0;
    if unsafe { pa_stream_peek(stream, &mut data, &mut length) } < 0 {
        return;
    }
    if !data.is_null() && length >= std::mem::size_of::<f32>() {
        let count = length / std::mem::size_of::<f32>();
        let samples = unsafe { std::slice::from_raw_parts(data as *const f32, count) };
        let sum_sq: f32 = samples
            .iter()
            .copied()
            .filter(|v| v.is_finite())
            .map(|v| v * v)
            .sum();
        let rms = (sum_sq / count as f32).sqrt().clamp(0.0, 1.0);
        (session.on_level)(rms);
    }
    if length > 0 {
        unsafe {
            pa_stream_drop(stream);
        }
    }
}

fn set_default_source_step(ctx: *mut c_void, req_ptr: *mut InputSwitchRequest) {
    let req = unsafe { &*req_ptr };
    let Ok(cname) = CString::new(req.source_name.as_str()) else {
        let req = unsafe { Box::from_raw(req_ptr) };
        req.inner.switching_input.set(false);
        emit_backend_error(&req.inner, "Invalid input device name.");
        return;
    };
    unsafe {
        unref_op(pa_context_set_default_source(
            ctx,
            cname.as_ptr(),
            Some(on_default_source_done),
            req_ptr as *mut c_void,
        ));
    }
}

extern "C" fn on_source_port_switch_done(ctx: *mut c_void, success: c_int, userdata: *mut c_void) {
    let req_ptr = userdata as *mut InputSwitchRequest;
    if success == 0 || ctx.is_null() {
        let req = unsafe { Box::from_raw(req_ptr) };
        req.inner.switching_input.set(false);
        let msg = if !ctx.is_null() {
            unsafe { cstr_to_string(pa_strerror(pa_context_errno(ctx))) }
        } else {
            "Unknown error".to_owned()
        };
        emit_backend_error(&req.inner, &format!("Failed to switch input port: {msg}"));
        schedule_refresh(&req.inner);
        return;
    }
    set_default_source_step(ctx, req_ptr);
}

extern "C" fn on_default_source_done(ctx: *mut c_void, success: c_int, userdata: *mut c_void) {
    let req = unsafe { Box::from_raw(userdata as *mut InputSwitchRequest) };
    req.inner.switching_input.set(false);
    if success == 0 {
        let msg = if !ctx.is_null() {
            unsafe { cstr_to_string(pa_strerror(pa_context_errno(ctx))) }
        } else {
            "Unknown error".to_owned()
        };
        emit_backend_error(&req.inner, &format!("Failed to switch default input device: {msg}"));
    }
    schedule_refresh(&req.inner);
}

fn classify_device(
    proplist: *mut c_void,
    active_port: *const PaPortInfo,
    name: &str,
    description: &str,
    is_input: bool,
) -> (DeviceKind, Availability) {
    let availability = if !active_port.is_null() {
        let port = unsafe { &*active_port };
        match port.available {
            PA_PORT_AVAILABLE_YES => Availability::Available,
            PA_PORT_AVAILABLE_NO => Availability::Unavailable,
            _ => Availability::Unknown,
        }
    } else {
        Availability::Unknown
    };

    let form_factor = proplist_str(proplist, "device.form_factor").to_lowercase();
    let bus = proplist_str(proplist, "device.bus").to_lowercase();
    let port_name = if !active_port.is_null() {
        unsafe { cstr_to_string((*active_port).name) }.to_lowercase()
    } else {
        String::new()
    };
    let lower_desc = description.to_lowercase();
    let lower_name = name.to_lowercase();

    let kind = if bus == "bluetooth" || lower_name.contains("bluez") {
        DeviceKind::Bluetooth
    } else if port_name.contains("hdmi") || lower_desc.contains("hdmi") || lower_desc.contains("displayport") {
        DeviceKind::Hdmi
    } else if form_factor == "headset" || port_name.contains("headset") {
        DeviceKind::Headset
    } else if form_factor == "headphone" || port_name.contains("headphone") {
        DeviceKind::Headphones
    } else if form_factor == "webcam" || lower_desc.contains("webcam") {
        DeviceKind::Webcam
    } else if bus == "usb" {
        DeviceKind::Usb
    } else if is_input {
        DeviceKind::Microphone
    } else if port_name.contains("lineout") || port_name.contains("line-out") {
        DeviceKind::LineOut
    } else if form_factor == "speaker" || form_factor == "internal" || port_name.contains("speaker") {
        DeviceKind::Speakers
    } else {
        DeviceKind::Unknown
    };

    (kind, availability)
}

fn proplist_str(proplist: *mut c_void, key: &str) -> String {
    if proplist.is_null() {
        return String::new();
    }
    let Ok(ckey) = CString::new(key) else {
        return String::new();
    };
    unsafe { cstr_to_string(pa_proplist_gets(proplist, ckey.as_ptr())) }
}

unsafe fn cstr_to_string(ptr: *const c_char) -> String {
    if ptr.is_null() {
        String::new()
    } else {
        CStr::from_ptr(ptr).to_string_lossy().into_owned()
    }
}

unsafe fn unref_op(op: *mut c_void) {
    if !op.is_null() {
        pa_operation_unref(op);
    }
}

fn pa_to_percent(vol: u32) -> u32 {
    ((f64::from(vol) / f64::from(PA_VOLUME_NORM)) * 100.0)
        .round()
        .clamp(0.0, 153.0) as u32
}

fn percent_to_pa(percent: u32) -> u32 {
    ((f64::from(percent.clamp(0, 153)) / 100.0) * f64::from(PA_VOLUME_NORM)).round() as u32
}

fn compute_max_volume_percent(flags: c_uint, current_percent: u32) -> u32 {
    let allow_above_100 = gio::SettingsSchemaSource::default()
        .and_then(|s| s.lookup("org.gnome.desktop.sound", true))
        .is_some_and(|_| {
            gio::Settings::new("org.gnome.desktop.sound").boolean("allow-volume-above-100-percent")
        });
    let base = if allow_above_100 && (flags & PA_SINK_DECIBEL_VOLUME) != 0 {
        150
    } else {
        100
    };
    base.max(current_percent)
}

fn emit_backend_error(inner: &Rc<PulseInner>, msg: &str) {
    if let Some(cb) = inner.on_error.borrow().as_ref() {
        cb(msg.to_owned());
    }
}

fn set_default_sink_step(ctx: *mut c_void, req_ptr: *mut SwitchRequest) {
    let req = unsafe { &*req_ptr };
    let Ok(cname) = CString::new(req.sink_name.as_str()) else {
        let req = unsafe { Box::from_raw(req_ptr) };
        req.inner.switching_output.set(false);
        emit_backend_error(&req.inner, "Invalid output device name.");
        return;
    };
    unsafe {
        unref_op(pa_context_set_default_sink(
            ctx,
            cname.as_ptr(),
            Some(on_default_sink_done),
            req_ptr as *mut c_void,
        ));
    }
}

extern "C" fn on_port_switch_done(ctx: *mut c_void, success: c_int, userdata: *mut c_void) {
    let req_ptr = userdata as *mut SwitchRequest;
    if success == 0 || ctx.is_null() {
        let req = unsafe { Box::from_raw(req_ptr) };
        req.inner.switching_output.set(false);
        let msg = if !ctx.is_null() {
            unsafe { cstr_to_string(pa_strerror(pa_context_errno(ctx))) }
        } else {
            "Unknown error".to_owned()
        };
        emit_backend_error(&req.inner, &format!("Failed to switch output port: {msg}"));
        schedule_refresh(&req.inner);
        return;
    }
    set_default_sink_step(ctx, req_ptr);
}

extern "C" fn on_default_sink_done(ctx: *mut c_void, success: c_int, userdata: *mut c_void) {
    let req = unsafe { Box::from_raw(userdata as *mut SwitchRequest) };
    req.inner.switching_output.set(false);
    if success == 0 {
        let msg = if !ctx.is_null() {
            unsafe { cstr_to_string(pa_strerror(pa_context_errno(ctx))) }
        } else {
            "Unknown error".to_owned()
        };
        emit_backend_error(&req.inner, &format!("Failed to switch default output device: {msg}"));
        schedule_refresh(&req.inner);
        return;
    }
    // Migrate active non-event/non-test playback streams to the newly selected sink.
    if !ctx.is_null() {
        let target_idx = req.sink_index as usize;
        unsafe {
            unref_op(pa_context_get_sink_input_info_list(
                ctx,
                on_sink_input_for_move,
                target_idx as *mut c_void,
            ));
        }
    }
    schedule_refresh(&req.inner);
}

extern "C" fn on_sink_input_for_move(
    ctx: *mut c_void,
    info: *const PaSinkInputInfo,
    eol: c_int,
    userdata: *mut c_void,
) {
    if eol != 0 || info.is_null() || ctx.is_null() {
        return;
    }
    let target_sink_idx = userdata as usize as u32;
    let info = unsafe { &*info };
    if info.sink == target_sink_idx {
        return;
    }
    let role = proplist_str(info.proplist, "media.role");
    if role == "event" || role == "test" {
        return;
    }
    unsafe {
        unref_op(pa_context_move_sink_input_by_index(
            ctx,
            info.index,
            target_sink_idx,
            None,
            std::ptr::null_mut(),
        ));
    }
}

extern "C" fn on_profile_result(ctx: *mut c_void, success: c_int, userdata: *mut c_void) {
    let inner = unsafe { Rc::from_raw(userdata as *const PulseInner) };
    if success == 0 {
        let msg = if !ctx.is_null() {
            unsafe { cstr_to_string(pa_strerror(pa_context_errno(ctx))) }
        } else {
            "Unknown error".to_owned()
        };
        if let Some(cb) = inner.on_error.borrow().as_ref() {
            cb(format!("Failed to switch output profile: {msg}"));
        }
    }
}

extern "C" fn on_test_stream_state(stream: *mut c_void, userdata: *mut c_void) {
    if userdata.is_null() {
        return;
    }
    let session = unsafe { &*(userdata as *const TestSession) };
    let state = unsafe { pa_stream_get_state(stream) };
    if state == PA_STREAM_FAILED {
        finish_test_session(&session.inner, Some("Output test playback failed.".to_owned()));
    }
}

extern "C" fn on_test_write(stream: *mut c_void, nbytes: usize, userdata: *mut c_void) {
    if userdata.is_null() {
        return;
    }
    let session = unsafe { &mut *(userdata as *mut TestSession) };
    if session.draining {
        return;
    }
    let raw_bytes: &[u8] = unsafe {
        std::slice::from_raw_parts(
            session.samples.as_ptr() as *const u8,
            session.samples.len() * std::mem::size_of::<f32>(),
        )
    };
    if session.byte_offset < raw_bytes.len() {
        let remaining = raw_bytes.len() - session.byte_offset;
        let to_write = nbytes.min(remaining);
        let aligned = to_write - (to_write % 8);
        if aligned > 0 {
            let chunk = &raw_bytes[session.byte_offset..session.byte_offset + aligned];
            unsafe {
                pa_stream_write(stream, chunk.as_ptr() as *const c_void, aligned, None, 0, 0);
            }
            session.byte_offset += aligned;
        }
    }
    if session.byte_offset >= raw_bytes.len() {
        session.draining = true;
        unsafe {
            pa_stream_set_write_callback(stream, None, std::ptr::null_mut());
            unref_op(pa_stream_drain(stream, Some(on_test_drained), userdata));
        }
    }
}

extern "C" fn on_test_drained(_stream: *mut c_void, success: c_int, userdata: *mut c_void) {
    if userdata.is_null() {
        return;
    }
    let session = unsafe { &*(userdata as *const TestSession) };
    let err = (success == 0).then(|| "Output test playback did not complete cleanly.".to_owned());
    finish_test_session(&session.inner, err);
}

fn finish_test_session(inner: &Rc<PulseInner>, err: Option<String>) {
    if let Some(session_ptr) = inner.output_test.borrow_mut().take() {
        let session = unsafe { Box::from_raw(session_ptr) };
        unsafe {
            pa_stream_set_write_callback(session.stream, None, std::ptr::null_mut());
            pa_stream_disconnect(session.stream);
            pa_stream_unref(session.stream);
        }
        (session.on_finished)(err);
    }
}

/// Generates a 0.75-second stereo test chime (440 Hz + 554.37 Hz) with smooth fade-in/out.
fn generate_test_tone(sample_rate: u32) -> Vec<f32> {
    let total_frames = (sample_rate as usize * 3) / 4;
    let fade_frames = (sample_rate as usize) / 20;
    let mut out = Vec::with_capacity(total_frames * 2);
    for i in 0..total_frames {
        let t = i as f32 / sample_rate as f32;
        let env = if i < fade_frames {
            i as f32 / fade_frames as f32
        } else if i + fade_frames > total_frames {
            (total_frames - i) as f32 / fade_frames as f32
        } else {
            1.0
        };
        let tone = (2.0 * std::f32::consts::PI * 440.0 * t).sin() * 0.6
            + (2.0 * std::f32::consts::PI * 554.37 * t).sin() * 0.4;
        let sample = tone * env * 0.22;
        out.push(sample);
        out.push(sample);
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn volume_percent_round_trip() {
        assert_eq!(pa_to_percent(0), 0);
        assert_eq!(pa_to_percent(PA_VOLUME_NORM), 100);
        assert_eq!(pa_to_percent(percent_to_pa(50)), 50);
        assert_eq!(pa_to_percent(percent_to_pa(125)), 125);
        assert_eq!(pa_to_percent(percent_to_pa(150)), 150);
    }

    #[test]
    fn fallback_prefers_available_device() {
        let make = |name: &str, availability: Availability| AudioDevice {
            id: name.into(),
            index: 0,
            name: name.into(),
            port_name: None,
            monitor_source_name: None,
            description: name.into(),
            card_index: None,
            kind: DeviceKind::Speakers,
            availability,
            is_default: false,
            volume_percent: 100,
            max_volume_percent: 100,
            supports_volume: true,
            supports_mute: true,
            muted: false,
            supports_balance: true,
            balance: 0.0,
        };
        let devs = vec![
            make("unplugged", Availability::Unavailable),
            make("unknown", Availability::Unknown),
            make("plugged", Availability::Available),
        ];
        assert_eq!(best_fallback_device(&devs).unwrap().name, "plugged");
    }
}
