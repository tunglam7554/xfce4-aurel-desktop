/* core/manager.h - owns the list of services and their lifetime. */
#ifndef CC_MANAGER_H
#define CC_MANAGER_H

#include "core/service.h"

G_BEGIN_DECLS

typedef struct _CcManager CcManager;

CcManager  *cc_manager_new      (void);
void        cc_manager_add      (CcManager *m, CcService *service);  /* takes ownership */
GPtrArray  *cc_manager_services (CcManager *m);
/* Idempotent. Services only touch the system once this is called. */
void        cc_manager_start    (CcManager *m);
void        cc_manager_free     (CcManager *m);

G_END_DECLS
#endif
