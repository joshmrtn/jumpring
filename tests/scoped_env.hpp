#pragma once

#include <cstdlib>
#include <optional>
#include <string>
#include <utility>

// Sets an environment variable, or removes it without a value, and puts the old
// one back at the end of the scope. ASCII only.
class ScopedEnv {
public:
  explicit ScopedEnv(std::string name,
                     const std::optional<std::string>& value = std::nullopt)
      : name_(std::move(name)) {
    if (const char* const old = std::getenv(name_.c_str())) {
      old_ = old;
    }
    set(value);
  }
  ~ScopedEnv() { set(old_); }
  ScopedEnv(const ScopedEnv&) = delete;
  ScopedEnv& operator=(const ScopedEnv&) = delete;

private:
  void set(const std::optional<std::string>& value) const {
#ifdef _WIN32
    // An empty value removes the variable.
    _putenv_s(name_.c_str(), value.value_or("").c_str());
#else
    if (value) {
      setenv(name_.c_str(), value->c_str(), 1);
    } else {
      unsetenv(name_.c_str());
    }
#endif
  }

  std::string name_;
  std::optional<std::string> old_;
};
