//! Small blocking D-Bus helpers. Call them from worker threads.

use gtk::gio;
use gtk::gio::prelude::*;
use gtk::glib;
use std::collections::HashMap;

pub const PROPERTIES: &str = "org.freedesktop.DBus.Properties";

pub fn call(
    bus: gio::BusType,
    name: &str,
    path: &str,
    interface: &str,
    method: &str,
    parameters: Option<glib::Variant>,
) -> Result<glib::Variant, String> {
    let connection =
        gio::bus_get_sync(bus, gio::Cancellable::NONE).map_err(|e| e.message().to_owned())?;
    connection
        .call_sync(
            Some(name),
            path,
            interface,
            method,
            parameters.as_ref(),
            None::<&glib::VariantTy>,
            gio::DBusCallFlags::ALLOW_INTERACTIVE_AUTHORIZATION,
            -1,
            gio::Cancellable::NONE,
        )
        .map_err(|e| e.message().to_owned())
}

pub fn properties(name: &str, path: &str, interface: &str) -> Option<HashMap<String, glib::Variant>> {
    let reply = call(
        gio::BusType::System,
        name,
        path,
        PROPERTIES,
        "GetAll",
        Some((interface,).to_variant()),
    )
    .ok()?;
    reply.child_value(0).get()
}

/// A proxy whose service is running (or could be started), else `None`.
pub fn proxy(bus: gio::BusType, name: &str, path: &str, interface: &str) -> Option<gio::DBusProxy> {
    let proxy = gio::DBusProxy::for_bus_sync(
        bus,
        gio::DBusProxyFlags::NONE,
        None,
        name,
        path,
        interface,
        gio::Cancellable::NONE,
    )
    .ok()?;
    proxy.name_owner().is_some().then_some(proxy)
}
