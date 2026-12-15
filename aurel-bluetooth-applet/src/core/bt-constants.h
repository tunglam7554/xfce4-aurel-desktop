/* Centralised layout constants. Change popup size / spacing / icon sizes here only. */
#ifndef BT_CONSTANTS_H
#define BT_CONSTANTS_H

#define _(s) (s)

/* Popup (fixed; never depends on device count or name length) */
#define BT_POPUP_WIDTH          360
#define BT_POPUP_HEIGHT         480
#define BT_HEADER_HEIGHT        64
#define BT_FOOTER_HEIGHT        56

/* Device rows */
#define BT_ROW_HEIGHT           56
#define BT_DEVICE_ICON_SIZE     24
#define BT_SIGNAL_ICON_SIZE     16
#define BT_SPINNER_SIZE         16
#define BT_ACTION_AREA_WIDTH    (BT_SPINNER_SIZE + BT_ICON_BUTTON_SIZE * 2 + BT_SPACING * 2)

/* Icon buttons */
#define BT_ICON_BUTTON_SIZE     32
#define BT_ACTION_ICON_SIZE     16
#define BT_HEADER_ICON_SIZE     24
#define BT_EMPTY_ICON_SIZE      48

#define BT_SPACING              8

/* Behaviour */
#define BT_SCAN_TIMEOUT_SECONDS     30   /* auto-stop our own discovery session */
#define BT_FAILED_RESET_SECONDS     6    /* how long a "failed" row state is shown */
#define BT_STATUS_RESET_SECONDS     6
#define BT_CONNECT_TIMEOUT_MS       60000
#define BT_PAIR_TIMEOUT_MS          120000
#define BT_DISCONNECT_TIMEOUT_MS    30000

#endif
