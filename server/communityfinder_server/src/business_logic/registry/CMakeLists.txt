# GD4: the guide's content as files (server/communityfinder_server/data): reading
# them, checking them, and adding them to a database. Only the loader needs one.
target_sources(communityfinder_core PRIVATE
    content_text.h
    content_text.cpp
    front_matter.h
    front_matter.cpp
    registry_checker.h
    registry_checker.cpp
    registry_command.h
    registry_command.cpp
    registry_files.h
    registry_files.cpp
    registry_loader.h
    registry_loader.cpp
)

target_sources(communityfinder_test_cases PUBLIC
    content_text_test.cpp
    front_matter_test.cpp
    registry_checker_test.cpp
    registry_command_test.cpp
    registry_data_test.cpp
    registry_data_test_support.h
    registry_data_test_support.cpp
    registry_files_test.cpp
    registry_loader_test.cpp
    registry_test_support.h
    registry_test_support.cpp
)
