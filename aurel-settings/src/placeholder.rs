use crate::widgets::dim_label;
use gtk::prelude::*;

/// Shown for pages that are not implemented yet.
pub fn build(body: &gtk::Box, _page_header: crate::widgets::PageHeader) {
    let note = dim_label(
        "This settings page is ready for XFCE integration. Controls will appear here as support is added.",
    );
    note.set_margin_top(18);
    body.pack_start(&note, false, false, 0);
}
