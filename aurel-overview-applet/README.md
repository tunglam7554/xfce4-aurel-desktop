# xfce4-workspace-overview (Phase 1)

## Dependencies (Debian)
    sudo apt install build-essential meson ninja-build pkg-config \
      libgtk-3-dev libxfce4panel-2.0-dev libxfce4util-dev
Later phases: libwnck-3-dev libx11-dev libxcomposite-dev libxdamage-dev libxfixes-dev libcairo2-dev

## Build & install
    meson setup build --prefix=/usr
    ninja -C build
    sudo ninja -C build install
    xfce4-panel -r

Then: right-click panel > Panel > Add New Items > "Workspace Overview".

## Keyboard shortcut

Bind one of these commands in **Settings > Keyboard > Application Shortcuts**:

    xfce4-panel --plugin-event=workspaceoverview:open
    xfce4-panel --plugin-event=workspaceoverview:toggle

`close` is also available with `xfce4-panel --plugin-event=workspaceoverview:close`.

## Uninstall
    sudo ninja -C build uninstall && xfce4-panel -r
