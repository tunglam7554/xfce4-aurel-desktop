/* core/log.h - copy the plugin's warnings and errors into a log file. */
#ifndef CC_LOG_H
#define CC_LOG_H

#include <glib.h>

G_BEGIN_DECLS

/* Safe to call once per plugin instance; only the first call has an effect. */
void cc_log_init (void);

G_END_DECLS
#endif
