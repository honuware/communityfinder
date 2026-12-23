#include "events_reviewer.h"

#include <exception>

#include "business_logic/auth/session.h"
#include "db_schema/events.h"
#include "endpoints/endpoint_auth_helper.h"

namespace Endpoints {

bool HoldsManageEvents(EndpointAuthHelper& endpointAuthHelper, Transaction& transaction) {
    Auth::Session& session = endpointAuthHelper.GetSession();
    if (!session.IsLoggedIn()) {
        return false;
    }
    try {
        return session.ActiveUserHasPermission(transaction, DbSchema::kPermissionManageEvents);
    }
    catch (const std::exception&) {
        // Thrown when the permission isn't seeded. Fail closed, as
        // RequirePermission does.
        return false;
    }
}

}  // namespace Endpoints
