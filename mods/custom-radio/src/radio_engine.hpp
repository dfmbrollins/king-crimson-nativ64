// Stand-in for upstream's radio_engine.hpp: the ported files only need the log callback type.
#pragma once
namespace fm {
using LogFn = void (*)(const char* fmt, ...);
}
