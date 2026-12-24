cmake_minimum_required(VERSION 3.24)
project(communityfinder)

set(CMAKE_CXX_STANDARD 20)

# CMP0167 (FindBoost removal) only exists in CMake 3.30+, and cmake_policy(SET) on
# an unknown policy is a hard ERROR. Guard it so configure works on the 3.25 that
# Debian bookworm (the gcc:14.2.0 docker/CI builder) installs. On <3.30 the policy
# doesn't exist and FindBoost is the only lookup path anyway, so Linux is
# unaffected by this setting either way.
#
# NEW (config mode) since the dev boxes moved to CMake 4.4 — VS2026 migration
# Phase 1.3; honuware and knottyyoga made the same flip. Conan's CMakeDeps writes
# the BoostConfig.cmake this now resolves through, and FindBoost is on the removal
# track. Verified against this repo's generated conan/conan/ folder (Boost 1.86,
# CMake 4.4.3): find_package(Boost 1.83 REQUIRED COMPONENTS filesystem) below
# succeeds, and Boost::filesystem plus the boost::boost target behind ${BOOST_LIB}
# are both declared. Caveat: config mode does not enforce COMPONENTS the way
# FindBoost did (no Boost_filesystem_FOUND is set), so that clause is now
# documentation rather than a check.
if(POLICY CMP0167)
    cmake_policy(SET CMP0167 NEW)
endif()

# NOTE: this block is intentionally INERT (carried over verbatim from knottyyoga).
# `!WIN32` is an undefined CMake variable, so the branch is ALWAYS false and never
# runs — the compiler, C++ standard, and flags all come from the Conan toolchain +
# CMAKE_CXX_STANDARD above. Do NOT "fix" this to `if(NOT WIN32)`: that activates the
# dead `set(CMAKE_C_COMPILER "/usr/bin/gcc")`, which points at a path that does not
# exist in the gcc:14.2.0 image (gcc lives under /usr/local), breaking honuware's
# project() during FetchContent with "not a full path to an existing compiler tool".
if(!WIN32)
    set(CMAKE_C_COMPILER "/usr/bin/gcc")
    set(CMAKE_CXX_COMPILER "/usr/bin/g++")
    add_definitions(-D_GLIBCXX_USE_CXX11_ABI=1)
    add_compile_options(-std=c++20)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c++20")
endif()

if(WIN32)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /std:c++20 /EHsc /MDd /Zi /Od /wd4267 /wd4244 /wd4996 /D_DEBUG /DDEBUG /DEBUG /D_WIN32_WINNT=0x0601")
    set(PDB_NAME "${LINK_FLAGS} /DEBUG /PDB")
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS 1)

# Reject any target_link_libraries item that is not an actual CMake target, so a
# bare/typo'd library name fails configuration instead of silently resolving to a
# system library. Must be set BEFORE any target is created.
set(CMAKE_LINK_LIBRARIES_ONLY_TARGETS ON)

# The app-superset component layer DAG + the honuware_add_component /
# honuware_validate_layering helpers that make it a build-time invariant.
include(${CMAKE_CURRENT_LIST_DIR}/cmake/honuware_layering.cmake)

# Static libpq (pulled transitively by libpqxx) auto-detects GSSAPI from system
# headers; the Conan recipe exposes no option to declare it, so link it ourselves.
# Appended at the very end of the link line (after all Conan static archives) —
# GNU ld processes left-to-right and would discard gssapi_krb5 symbols otherwise.
if(NOT WIN32)
    set(CMAKE_CXX_STANDARD_LIBRARIES "${CMAKE_CXX_STANDARD_LIBRARIES} -lgssapi_krb5")
endif()

# The APP targets that sit above the honuware stack:
#   communityfinder_core       = THE APP LIBRARY (app config seams, schema/migration
#                                composition, app endpoints + the web_app.cpp routing
#                                table). Links every honuware component it uses PUBLIC
#                                (edges in src/CMakeLists.txt). Top of the DAG.
#   communityfinder_test_cases = the APP test-case bag (app *_test.cpp only). The
#                                component test cases build into honuware_tests
#                                (honuware sets HONUWARE_TESTS_TARGET in its own
#                                scope); the app test exe links honuware_tests to
#                                keep running them (test/CMakeLists.txt).
# Both are declared through the app-superset DAG; honuware_validate_layering() at the
# end enforces it. The leaf executables (communityfinder_server below, and
# communityfinder_database_helper / _test_helper / _helper under src/) sit outside it.
honuware_add_component(NAME communityfinder_core)
honuware_add_component(NAME communityfinder_test_cases)

# Compose the committed Windows profile into the provider's profile list.
# conan_provider.cmake reads CONAN_HOST_PROFILE (its own default is
# "default;auto-cmake") and turns each entry into a --profile:host= flag, so a
# profile file that is merely committed to the repo does NOTHING until it is named
# here.
#
# "default" -- the machine-local ~/.conan2/profiles/default -- is deliberately NOT
# in the list. Every setting it carries is also produced by auto-cmake, which
# composes after it and wins, so its only real contribution was stale values. It is
# also disposable: the docker/CI images and package/build_linux_release.sh all run
# `conan profile detect --force`, which overwrites anything hand-edited into it.
# Leaving it out makes the host profile deterministic and version-controlled.
# CONAN_BUILD_PROFILE still uses "default"; the build context is machine-specific.
#
# Ours goes BEFORE auto-cmake so the CMake-derived settings still win. It
# contributes only a [tool_requires] floor for Boost's build engine, which applies
# from the host profile alone (verified). See conan/profiles/windows for why.
#
# Normal variable, not a cache entry: the provider created the cache entry at
# project() time and a normal variable in this scope shadows it for the
# find_package() below, which is where the provider macro runs. WIN32-only -- it
# addresses an MSVC toolset problem, and the Linux build drives Conan directly
# without consulting CONAN_HOST_PROFILE.
if(WIN32)
    set(CONAN_HOST_PROFILE
        "${CMAKE_CURRENT_LIST_DIR}/conan/profiles/windows;auto-cmake")
endif()

# The conan_provider.cmake language-service provider is DEFERRED and won't run until
# something is requested, so ConanLibImports.cmake won't exist yet. A benign
# find_package for a piece of Boost forces it. It is also the FIRST find_package in
# the build, which is what makes the CONAN_HOST_PROFILE above take effect.
find_package(Boost 1.83 REQUIRED COMPONENTS filesystem)

# Conan2-generated find_package calls + ${..._LIB} vars (from conanfile init()).
include(ConanLibImports.cmake)

# Pull the honuware components from the shared repo, pinned to a SHA. Placed AFTER
# Conan so honuware's component/link declarations resolve ${CROW_LIB}/${PQXX_LIB}/
# ${GTEST_LIB}/... from OUR ConanLibImports (our conanfile is a superset of
# honuware's). honuware's dual-mode top-level (PROJECT_IS_TOP_LEVEL==OFF) declares
# honuware_foundation/_data/_services/_square/_scheduler/_platform/_testing/_tests +
# their edges + include roots, and sets HONUWARE_TESTS_TARGET=honuware_tests in its
# own scope. Must run BEFORE add_subdirectory(src)/add_subdirectory(test).
#
# Local cross-repo co-development: point at a working checkout instead of the pinned
# SHA with -DFETCHCONTENT_SOURCE_DIR_HONUWARE=<path-to-server_components>.
include(FetchContent)
FetchContent_Declare(
    honuware
    GIT_REPOSITORY https://github.com/honuware/server_components.git
    GIT_TAG        062db2eec345c4d02d6b19360cae79d38b83d3af
)
FetchContent_MakeAvailable(honuware)

# Windows only: <windows.h> renames SendMessage and GetMessage to SendMessageA and
# GetMessageA, and honuware's helpdesk has methods with those names. The honuware
# files below include Crow (and so <windows.h>) before the classes' headers, and so
# call names that the files defining the methods (which never see <windows.h>) don't
# define: two unresolved externals in every program that links honuware_platform.
# cmake/win32_plain_method_names.h, force-included, takes the two macros away for
# just these files. A honuware file that newly fails the same way is added here; the
# list goes once honuware's own names no longer meet the macros.
if(WIN32)
    set(HONUWARE_SOURCES_CALLING_WINDOWS_MACRO_NAMES
        components/platform/endpoints/assistant.cpp
    )
    foreach(source ${HONUWARE_SOURCES_CALLING_WINDOWS_MACRO_NAMES})
        if(NOT EXISTS "${honuware_SOURCE_DIR}/${source}")
            message(FATAL_ERROR
                "honuware no longer has ${source}: take it out of "
                "HONUWARE_SOURCES_CALLING_WINDOWS_MACRO_NAMES")
        endif()
        # TARGET_DIRECTORY: a source file's properties are read in the folder its
        # target was made in, which is honuware's, not this one.
        set_source_files_properties("${honuware_SOURCE_DIR}/${source}"
            TARGET_DIRECTORY honuware_platform
            PROPERTIES COMPILE_OPTIONS
                "/FI${CMAKE_CURRENT_LIST_DIR}/cmake/win32_plain_method_names.h")
    endforeach()
endif()

target_include_directories(communityfinder_test_cases PUBLIC ${CMAKE_CURRENT_LIST_DIR})

# Our app tree (src) + the app test exe (test) — both link the honuware_* targets
# FetchContent created above.
add_subdirectory(src)
add_subdirectory(test)

# GD4: the guide's content files (data/) and the tests' made-up ones
# (test/registry_fixture), beside each program that reads them. The build container
# sees only server/, and a slot's programs only the build volume, so a program can't
# read them from the source tree.
#
# A target of its own, not a post-build step: that would run only when a program
# relinks, and an edited page changes no source. Each folder is removed first, so a
# deleted file doesn't live on in the copy. The fixture never goes beside the
# database helper, the one of the three that ships.
add_custom_target(communityfinder_data
    COMMENT "Copying the registry and content files beside the programs that read them")
foreach(program
        communityfinder_database_helper communityfinder_test_helper communityfinder_tests)
    add_custom_command(TARGET communityfinder_data POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -rf "$<TARGET_FILE_DIR:${program}>/data"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:${program}>/data"
        VERBATIM)
    add_dependencies(${program} communityfinder_data)
endforeach()
foreach(program communityfinder_test_helper communityfinder_tests)
    add_custom_command(TARGET communityfinder_data POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -rf "$<TARGET_FILE_DIR:${program}>/registry_fixture"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/test/registry_fixture"
            "$<TARGET_FILE_DIR:${program}>/registry_fixture"
        VERBATIM)
endforeach()
# Where the tests find their copies. PUBLIC, as the test sources are: they compile
# into the test program too.
target_compile_definitions(communityfinder_test_cases PUBLIC
    COMMUNITYFINDER_DATA_FOLDER="$<TARGET_FILE_DIR:communityfinder_tests>/data"
    COMMUNITYFINDER_REGISTRY_FIXTURE_FOLDER="$<TARGET_FILE_DIR:communityfinder_tests>/registry_fixture")

# Now that every component's link edges are declared, enforce the layer DAG against
# the fully-resolved link graph.
honuware_validate_layering()

set(
    SOURCE_FILES
    src/main.cpp
)

add_executable(communityfinder_server ${SOURCE_FILES})

if(WIN32)
    set_target_properties(communityfinder_server PROPERTIES LINK_FLAGS "/PDB:communityfinder_server.pdb")
endif()

target_link_libraries(communityfinder_server PUBLIC communityfinder_core)

# Copy the CA certificate bundle to the build output for SSL verification (the HTTP
# client resolves it at the CWD-relative certs/cacert.pem).
add_custom_command(TARGET communityfinder_server POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/certs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/certs/cacert.pem"
        "${CMAKE_BINARY_DIR}/certs/cacert.pem"
    COMMENT "Copying CA certificate bundle to build output"
)
