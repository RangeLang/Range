/* Every layer of the compiler in one translation unit, so a test reaches the
 * functions each layer keeps static. A test renames main before including it. */
#include "../../Range/Compiler/Source/resolution.c"
#include "../../Range/Compiler/Source/macros.c"
#include "../../Range/Compiler/Source/typing.c"
#include "../../Range/Compiler/Source/evaluator.c"
#include "../../Range/Compiler/Source/codegen.c"
#include "../../Range/Compiler/Source/gpu.c"
#include "../../Range/Compiler/Source/compiler.c"
