#pragma once

#include <memory>
#include <spdlog/spdlog.h>
#include <spdlog/fmt/ostr.h>

namespace Planets {

class Log {
public:
    static void Init();

    static std::shared_ptr<spdlog::logger>& GetCoreLogger() { return s_CoreLogger; }
    static std::shared_ptr<spdlog::logger>& GetClientLogger() { return s_ClientLogger; }

private:
    static std::shared_ptr<spdlog::logger> s_CoreLogger;
    static std::shared_ptr<spdlog::logger> s_ClientLogger;
};

} // namespace Planets

// Macro per l'Engine (Core)
#define PL_CORE_TRACE(...)    ::Planets::Log::GetCoreLogger()->trace(__VA_ARGS__)
#define PL_CORE_INFO(...)     ::Planets::Log::GetCoreLogger()->info(__VA_ARGS__)
#define PL_CORE_WARN(...)     ::Planets::Log::GetCoreLogger()->warn(__VA_ARGS__)
#define PL_CORE_ERROR(...)    ::Planets::Log::GetCoreLogger()->error(__VA_ARGS__)
#define PL_CORE_CRITICAL(...) ::Planets::Log::GetCoreLogger()->critical(__VA_ARGS__)

// Macro per l'Applicazione / Gioco (Client)
#define PL_TRACE(...)         ::Planets::Log::GetClientLogger()->trace(__VA_ARGS__)
#define PL_INFO(...)          ::Planets::Log::GetClientLogger()->info(__VA_ARGS__)
#define PL_WARN(...)          ::Planets::Log::GetClientLogger()->warn(__VA_ARGS__)
#define PL_ERROR(...)         ::Planets::Log::GetClientLogger()->error(__VA_ARGS__)
#define PL_CRITICAL(...)      ::Planets::Log::GetClientLogger()->critical(__VA_ARGS__)
