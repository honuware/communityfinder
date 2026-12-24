#pragma once

#include "sql_util/database_access/transaction.h"

class EndpointAuthHelper;

namespace Endpoints {

// Whether the caller holds manage_events. A quiet check, not RequirePermission:
// lacking it here just means the public view, never a 401/403.
bool HoldsManageEvents(EndpointAuthHelper& endpointAuthHelper, Transaction& transaction);

}  // namespace Endpoints
