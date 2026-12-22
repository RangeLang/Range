/* Every layer of the compiler in one translation unit, so a test reaches the
 * functions each layer keeps static. A test renames main before including it. */
#include "../../Range/Compiler/C/resolution.c"
#include "../../Range/Compiler/C/macros.c"
#include "../../Range/Compiler/C/typing.c"
#include "../../Range/Compiler/C/evaluator.c"
#include "../../Range/Compiler/C/codegen.c"
#include "../../Range/Compiler/C/gpu.c"
#include "../../Range/Compiler/C/compiler.c"
