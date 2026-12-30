# Aurel Settings -- Implementation Roadmap

## Project direction

Aurel Settings follows an **Easy Wins First** strategy: implement pages
with small scope, few dependencies, and straightforward system
integration before tackling complex hardware and connectivity features.

The goal is to provide a focused, modern settings experience without
duplicating existing XFCE configuration tools or rebuilding system
services.

## Current progress

  Section           Page                Status
  ----------------- ------------------- -----------
  Personalization   Appearance          Completed
  Personalization   Desktop             Completed
  System            Date & Time         Completed
  System            Language & Region   Completed
  System            User                Completed
  About             About               Completed
  Hardware          Power               Completed
  System            Notifications       Completed
  Hardware          Sound               Completed
  Hardware          Keyboard            Completed
  Hardware          Mouse & Touchpad    Completed
  System            Applications        Completed
  

## Implementation roadmap

### Easy -- implement first

  ------------------------------------------------------------------------
                         Order Page                  Initial scope
  ---------------------------- --------------------- ---------------------
                             1 Date & Time           Current date/time,
                                                     automatic time
                                                     synchronization,
                                                     automatic time zone,
                                                     time zone selection,
                                                     12/24-hour format

                             2 Language & Region     System locale,
                                                     language and regional
                                                     formats

                             3 Power                 Power behavior,
                                                     display timeout,
                                                     sleep and related
                                                     power settings

                             4 Notifications         Notification behavior
                                                     and Do Not Disturb,
                                                     using the existing
                                                     notification
                                                     infrastructure

                             5 Sound                 Audio output/input
                                                     devices, volume and
                                                     mute
  ------------------------------------------------------------------------

### Medium -- implement next

  ------------------------------------------------------------------------
                         Order Page                  Initial scope
  ---------------------------- --------------------- ---------------------
                             6 Keyboard              Keyboard layout,
                                                     repeat rate, input
                                                     behavior and
                                                     centralized shortcuts

                             7 Mouse & Touchpad      Pointer speed,
                                                     acceleration,
                                                     scrolling and
                                                     tap-to-click where
                                                     supported

                             8 Applications          Default applications
                                                     and file/application
                                                     associations

                             9 Panel                 Deferred. Consider
                                                     only lightweight
                                                     plugin
                                                     ordering/management
                                                     if a clear need
                                                     emerges
  ------------------------------------------------------------------------

### Hard -- defer until the core settings experience is mature

  ------------------------------------------------------------------------
                         Order Page                  Initial scope
  ---------------------------- --------------------- ---------------------
                            10 Display               Resolution, refresh
                                                     rate, scaling,
                                                     orientation and
                                                     multi-monitor
                                                     configuration

                            11 Network               NetworkManager
                                                     integration and
                                                     connection management

                            12 Bluetooth             BlueZ integration and
                                                     device management

                            13 Multitasking          Window behavior and
                                                     integration with the
                                                     existing Workspace
                                                     Manager
  ------------------------------------------------------------------------

## Panel decision

Do not implement a full Panel settings page for now.

-   Keep advanced panel configuration in the native XFCE Panel
    Configuration tool.
-   Do not duplicate XFCE panel settings inside Aurel Settings.
-   Reconsider a small Panel page later only if there is a concrete user
    need.
-   If implemented, initially limit it to managing or reordering panel
    plugins through supported XFCE mechanisms.

## Implementation principles

1.  **Easy Wins First:** prioritize small, independent pages before
    complex integrations.
2.  **Core functionality first:** implement essential, working controls
    before optional enhancements.
3.  **Use existing system services:** integrate with XFCE, D-Bus,
    Xfconf, systemd, NetworkManager, PipeWire/PulseAudio, BlueZ, and
    other native components as appropriate.
4.  **Avoid duplication:** do not recreate functionality already handled
    well by native XFCE tools.
5.  **Follow the existing project architecture:** reuse the current
    Aurel Settings stack and UI components; do not introduce a new
    framework without a clear technical reason.
6.  **Respect system capabilities:** detect available services and
    handle missing services, permissions, and unsupported features
    gracefully.
7.  **Keep scope focused:** do not add advanced options merely for
    feature parity with GNOME Settings.

## Delivery approach for each page

### Phase 1 -- Core functionality

-   Implement the essential controls.
-   Connect controls to the actual system settings or services.
-   Handle loading, errors, permissions, and unavailable services.
-   Verify that changes persist and are reflected by the desktop
    environment.

### Phase 2 -- Enhancements

-   Add secondary options only when they provide clear value.
-   Improve preview, discoverability, and interaction details.
-   Add broader hardware or environment compatibility where justified.

## Recommended immediate next step

Start with **Display** (order 10, Hard) or **Network** (order 11, Hard).

All Easy and active Medium pages (**Date & Time**, **Language & Region**, **Power**, **Notifications**, **Sound**, **Keyboard**, **Mouse & Touchpad**, **Applications**) are now complete (**Panel** is deferred).
