# App migration composition: app_migrations (the app stream, AD1's guide curator
# role first) + all_migrations (honuware framework migrations ++ app migrations,
# separate id namespaces).
target_sources(communityfinder_core PRIVATE
    app_migrations.h
    app_migrations.cpp
    all_migrations.h
    all_migrations.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    app_migrations_test.cpp
)
