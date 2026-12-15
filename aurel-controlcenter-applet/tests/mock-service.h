#ifndef MOCK_SERVICE_H
#define MOCK_SERVICE_H
#include "core/service.h"
/* Test double: flips state after a short delay. Only used by `make preview`. */
CcService *mock_service_new (const gchar *label, const gchar *on, const gchar *off,
                             gboolean initially_on, gboolean available);
#endif
