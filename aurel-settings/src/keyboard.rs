//! Keyboard page: input sources, with Add Input Source as a subpage.

use crate::pages::input_sources::InputSources;
use crate::pages::language::open_on_click;
use crate::widgets::PageHeader;
use gtk::prelude::*;
use std::rc::Rc;

pub fn build(page_body: &gtk::Box, page_header: PageHeader) {
    let stack = gtk::Stack::new();
    stack.set_transition_type(gtk::StackTransitionType::SlideLeftRight);
    stack.set_transition_duration(180);
    stack.set_vhomogeneous(false);
    let main = gtk::Box::new(gtk::Orientation::Vertical, 12);
    let add = gtk::Box::new(gtk::Orientation::Vertical, 12);
    stack.add_named(&main, "main");
    stack.add_named(&add, "add-input");
    page_body.pack_start(&stack, true, true, 0);

    let input = InputSources::new(&main, &add, &page_header);
    {
        let input = input.clone();
        page_header.set_unsaved_guard("keyboard", Rc::new(move || input.dirty()));
    }
    {
        let input = input.clone();
        stack.connect_unmap(move |_| input.discard());
    }
    // Pick up outside changes on every visit.
    {
        let input = input.clone();
        main.connect_map(move |_| input.reload());
    }
    let add_row = input.add_row.clone();
    open_on_click(&add_row, "Add Input Source", "add-input", "main", &stack, &page_header, move || {
        input.open_add()
    });
}
