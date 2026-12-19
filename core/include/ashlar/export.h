#pragma once

// ASHLAR_API marks every public class and function. It is empty for the static library; a
// host that builds Ashlar into a shared library defines it as its export/import macro (an
// Unreal module: ASHLAR_API=DLLEXPORT where the core is compiled, DLLIMPORT in modules that
// link it).

#ifndef ASHLAR_API
#define ASHLAR_API
#endif
