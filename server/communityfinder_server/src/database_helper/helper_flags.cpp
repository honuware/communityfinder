#include "database_helper/helper_flags.h"

std::string HelperFlagsError(const HelperFlags& flags) {
    const int modeCount = (flags.recreateDatabase ? 1 : 0) + (flags.installSchema ? 1 : 0)
        + (flags.migrate ? 1 : 0);
    if (modeCount > 1 || (modeCount == 0 && !flags.populateSampleData)) {
        return "Specify one of --recreate_database, --install_schema or --migrate, and/or "
               "--populate_sample_data.\n"
               "  --recreate_database     Drop + recreate the primary database from scratch.\n"
               "                          Requires HONUWARE_ALLOW_DESTRUCTIVE=1.\n"
               "  --install_schema        Install the schema and seed into the existing, empty\n"
               "                          database HONUWARE_DB_NAME names. Never drops or\n"
               "                          creates a database, and refuses one with tables.\n"
               "                          --force installs over them, dropping each table the\n"
               "                          schema defines; requires HONUWARE_ALLOW_DESTRUCTIVE=1.\n"
               "  --migrate               Apply pending schema migrations (non-destructive) to a\n"
               "                          database that already has the schema.\n"
               "  --populate_sample_data  Add made-up sample data: a small guide and four weeks\n"
               "                          of events from today. Safe to re-run. After the other\n"
               "                          when combined. Requires HONUWARE_ALLOW_DESTRUCTIVE=1.\n"
               "  (--create_tenant is wired in Phase 14 — multi-community control plane.)\n";
    }
    if (flags.force && !flags.installSchema) {
        return "--force only goes with --install_schema.\n";
    }
    return "";
}
