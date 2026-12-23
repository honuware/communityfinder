# App config seams: database name, secret keys/values (brand defaults), service
# account config, iCal brand config. These are the per-app values honuware's
# framework reads through its generic seams. Plus create_app_tables: the app
# halves of create_database (DDL list + seed), kept in the library so tests can
# run them; and populate_sample_data, database_helper --populate_sample_data's
# made-up dev data, here for the same reason. record_references (AD1) counts what
# still points at a record, for the curator editors' delete check.
target_sources(communityfinder_core PRIVATE
    app_database_config.h
    app_secret_keys.h
    app_secret_values.h
    app_secret_values.cpp
    app_service_account_config.h
    app_ical_config.h
    create_app_tables.h
    create_app_tables.cpp
    populate_sample_data.h
    populate_sample_data.cpp
    record_references.h
    record_references.cpp
    seeded_vocabulary.h
    seeded_vocabulary.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    app_seed_test_support.h
    app_seed_test_support.cpp
    app_secret_values_test.cpp
    create_app_tables_test.cpp
    destructive_env_test_support.h
    populate_sample_data_test.cpp
    record_references_test.cpp
)

add_subdirectory(events)
add_subdirectory(feedback)
add_subdirectory(guide)
add_subdirectory(jobs)
add_subdirectory(migration)
add_subdirectory(registry)
