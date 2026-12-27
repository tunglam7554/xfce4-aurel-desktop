//! The active XKB group, read, switched and watched through libX11. GDK does
//! not report group changes, so this uses its own connection.

use gtk::glib;
use std::ffi::{c_char, c_int, c_long, c_uint, c_ulong, c_void};

const CORE_KEYBOARD: c_uint = 0x100;
const STATE_NOTIFY: c_uint = 2;
const GROUP_MASK: c_ulong = 1 << 4;

#[link(name = "X11")]
extern "C" {
    fn XOpenDisplay(name: *const c_char) -> *mut c_void;
    fn XConnectionNumber(display: *mut c_void) -> c_int;
    fn XPending(display: *mut c_void) -> c_int;
    fn XNextEvent(display: *mut c_void, event: *mut c_long) -> c_int;
    fn XFlush(display: *mut c_void) -> c_int;
    fn XkbQueryExtension(
        display: *mut c_void,
        opcode: *mut c_int,
        event: *mut c_int,
        error: *mut c_int,
        major: *mut c_int,
        minor: *mut c_int,
    ) -> c_int;
    fn XkbGetState(display: *mut c_void, device: c_uint, state: *mut u64) -> c_int;
    fn XkbLockGroup(display: *mut c_void, device: c_uint, group: c_uint) -> c_int;
    fn XkbSelectEventDetails(
        display: *mut c_void,
        device: c_uint,
        event: c_uint,
        affect: c_ulong,
        details: c_ulong,
    ) -> c_int;
}

/// Lives as long as the application, so the connection is never closed.
#[derive(Clone, Copy)]
pub struct Keyboard(*mut c_void);

impl Keyboard {
    pub fn open() -> Option<Self> {
        // SAFETY: a null name selects $DISPLAY; all out-pointers are valid.
        unsafe {
            let display = XOpenDisplay(std::ptr::null());
            if display.is_null() {
                return None;
            }
            let (mut opcode, mut event, mut error, mut major, mut minor) = (0, 0, 0, 1, 0);
            let found = XkbQueryExtension(
                display, &mut opcode, &mut event, &mut error, &mut major, &mut minor,
            );
            (found != 0).then_some(Keyboard(display))
        }
    }

    pub fn active(self) -> Option<usize> {
        // Larger and more aligned than XkbStateRec, whose first byte is the group.
        let mut state = [0u64; 8];
        // SAFETY: the display is open and the buffer holds a whole XkbStateRec.
        let status = unsafe { XkbGetState(self.0, CORE_KEYBOARD, state.as_mut_ptr()) };
        (status == 0).then(|| usize::from(state[0].to_ne_bytes()[0]))
    }

    pub fn activate(self, group: usize) {
        // SAFETY: the display is open.
        unsafe {
            XkbLockGroup(self.0, CORE_KEYBOARD, group as c_uint);
            XFlush(self.0);
        }
    }

    /// Calls `changed` on the main thread whenever the active group changes.
    pub fn watch(self, changed: impl Fn() + 'static) {
        // SAFETY: the display is open.
        let fd = unsafe {
            XkbSelectEventDetails(self.0, CORE_KEYBOARD, STATE_NOTIFY, GROUP_MASK, GROUP_MASK);
            XFlush(self.0);
            XConnectionNumber(self.0)
        };
        glib::unix_fd_add_local(fd, glib::IOCondition::IN, move |_, condition| {
            if condition.intersects(glib::IOCondition::HUP | glib::IOCondition::ERR) {
                return glib::ControlFlow::Break;
            }
            // XEvent is a union padded to 24 longs.
            let mut event = [0 as c_long; 24];
            // SAFETY: the buffer is as large as XEvent.
            unsafe {
                while XPending(self.0) > 0 {
                    XNextEvent(self.0, event.as_mut_ptr());
                }
            }
            changed();
            glib::ControlFlow::Continue
        });
    }
}
