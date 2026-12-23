#include "app_person_merge_rules.h"

#include "business_logic/app_service_account_config.h"
#include "db_schema/listing_claims.h"

namespace Endpoints {

PersonMergeRulesService MakeAppPersonMergeRules() {
    PersonMergeRulesService service;
    service.rules
        .MoveRows(DbSchema::kListingClaimsTable)
        // The scheduler signs in as an account of its own; merged away, it would
        // be locked out.
        .RefuseAccountsWithEmailDomain(App::kServiceAccountEmailDomain)
        // An admin who merged their own account away would lose their session and
        // their roles in the same request.
        .RefuseTheSignedInAccountAsDuplicate();
    return service;
}

}  // namespace Endpoints
