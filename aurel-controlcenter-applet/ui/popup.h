#ifndef CC_POPUP_H
#define CC_POPUP_H

#include <gtk/gtk.h>
#include "core/manager.h"

G_BEGIN_DECLS
typedef struct _CcPopup CcPopup;
typedef void (*CcPopupSettingsFunc) (gpointer user_data);

CcPopup   *cc_popup_new    (CcManager *manager,
                            CcPopupSettingsFunc settings_func,
                            gpointer user_data);
GtkWindow *cc_popup_window (CcPopup *popup);
void       cc_popup_free   (CcPopup *popup);
G_END_DECLS
#endif
