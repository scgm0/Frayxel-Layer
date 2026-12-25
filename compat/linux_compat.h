/* Force-included shim so Frayxel's Windows-only headers/sources compile with GCC on Linux. */
#pragma once
#ifdef __GNUC__
#  ifndef __declspec
#    define __declspec(x)
#  endif
#endif
