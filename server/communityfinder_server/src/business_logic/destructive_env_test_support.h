#pragma once

#include <cstdlib>
#include <optional>
#include <string>

#include "util/destructive_guard.h"

// Test-only: sets HONUWARE_ALLOW_DESTRUCTIVE to `value` (nullptr: not set) for
// the scope, and puts back what was there. The old KNOTTYYOGA_ name, which the
// guard still reads, is cleared meanwhile, so a developer's own environment
// can't decide a test.
class ScopedDestructiveEnv {
public:
    explicit ScopedDestructiveEnv(const char* value)
        : previous_(Read(kDestructiveAllowedEnvVar)),
          previousLegacy_(Read(kDestructiveAllowedEnvVarLegacy)) {
        Write(kDestructiveAllowedEnvVar,
              value != nullptr ? std::optional<std::string>(value) : std::nullopt);
        Write(kDestructiveAllowedEnvVarLegacy, std::nullopt);
    }
    ~ScopedDestructiveEnv() {
        Write(kDestructiveAllowedEnvVar, previous_);
        Write(kDestructiveAllowedEnvVarLegacy, previousLegacy_);
    }
    ScopedDestructiveEnv(const ScopedDestructiveEnv&) = delete;
    ScopedDestructiveEnv& operator=(const ScopedDestructiveEnv&) = delete;

private:
    static std::optional<std::string> Read(const char* name) {
        const char* value = std::getenv(name);
        return value != nullptr ? std::optional<std::string>(value) : std::nullopt;
    }
    static void Write(const char* name, const std::optional<std::string>& value) {
#ifdef _WIN32
        _putenv_s(name, value ? value->c_str() : "");
#else
        if (value) {
            setenv(name, value->c_str(), /*overwrite=*/1);
        } else {
            unsetenv(name);
        }
#endif
    }

    std::optional<std::string> previous_;
    std::optional<std::string> previousLegacy_;
};
