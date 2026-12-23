# The test_helper REPL/dashboard (dev tool). Everything folds into the exe — a
# LEAF executable (not a DAG component), so it is exempt from
# honuware_validate_layering (which only governs HONUWARE_COMPONENTS).
#
# Standing convention: each later phase adds simulation commands under commands/
# for its hard-to-engineer scenarios (Phase 4: verified users / expired sessions;
# Phase 10: past/expired events; …).
add_executable(communityfinder_test_helper
    "main.cpp"
    command_flags.h
    command_flags.cpp
    command_registry.h
    command_registry.cpp
    command_runner.h
    command_runner.cpp
    console_colors.h
    commands/events_commands.h
    commands/events_commands.cpp
    commands/feedback_commands.h
    commands/feedback_commands.cpp
    commands/guide_commands.h
    commands/guide_commands.cpp
    commands/jobs_commands.h
    commands/jobs_commands.cpp
    commands/media_commands.h
    commands/media_commands.cpp
    commands/registry_commands.h
    commands/registry_commands.cpp
    commands/sample_data_commands.h
    commands/sample_data_commands.cpp
    commands/submission_commands.h
    commands/submission_commands.cpp
    commands/utility_commands.h
    commands/utility_commands.cpp
    repl/repl.h
    repl/repl.cpp
    dashboard/dashboard.h
    dashboard/dashboard.cpp
)

# The test_helper root must be on the include path — files in commands/, repl/,
# dashboard/ include command_runner.h / console_colors.h / command_registry.h by
# test_helper-relative path.
target_include_directories(communityfinder_test_helper PRIVATE ${CMAKE_CURRENT_LIST_DIR})

# The registry (its command-line parser), the flags, the runner and the command
# files also build into the app test bag, so their tests run each command against
# the test database. Nothing else executes the helper's code. The REPL, dashboard
# and main stay exe-only.
target_sources(communityfinder_test_cases PUBLIC
    command_flags.h
    command_flags.cpp
    command_flags_test.cpp
    command_registry.h
    command_registry.cpp
    command_registry_test.cpp
    command_runner.h
    command_runner.cpp
    command_runner_test.cpp
    commands/events_commands.h
    commands/events_commands.cpp
    commands/events_commands_test.cpp
    commands/feedback_commands.h
    commands/feedback_commands.cpp
    commands/feedback_commands_test.cpp
    commands/guide_commands.h
    commands/guide_commands.cpp
    commands/guide_commands_test.cpp
    commands/jobs_commands.h
    commands/jobs_commands.cpp
    commands/jobs_commands_test.cpp
    commands/media_commands.h
    commands/media_commands.cpp
    commands/media_commands_test.cpp
    commands/registry_commands.h
    commands/registry_commands.cpp
    commands/registry_commands_test.cpp
    commands/sample_data_commands.h
    commands/sample_data_commands.cpp
    commands/sample_data_commands_test.cpp
    commands/submission_commands.h
    commands/submission_commands.cpp
    commands/submission_commands_test.cpp
    commands/utility_commands.h
    commands/utility_commands.cpp
    commands/utility_commands_test.cpp
)
target_include_directories(communityfinder_test_cases PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(communityfinder_test_cases PUBLIC ${ABSL_LIB})

# core = the app lib (+ honuware foundation/data/services/platform PUBLIC). honuware_testing
# supplies MakeTestMailHelper (the --nosend_real_email path) and is NOT pulled in by
# core transitively, so link it directly. Plus the TUI (ftxui/replxx), flags (absl),
# and pqxx.
target_link_libraries(communityfinder_test_helper
    ${ABSL_LIB}
    ${PQXX_LIB}
    ${FTXUI_LIB}
    ${REPLXX_LIB}
    communityfinder_core
    honuware_testing
)

if(WIN32)
    set_target_properties(communityfinder_test_helper PROPERTIES
        LINK_FLAGS "/PDB:communityfinder_test_helper.pdb")
endif()
