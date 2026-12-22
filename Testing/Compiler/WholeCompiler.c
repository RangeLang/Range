/* Every layer of the compiler in one translation unit, so a test reaches the
 * functions each layer keeps static. Testing/Tools/build-compiler-test links
 * it with the compiler's Range half. */
#include "../../Range/Compiler/C/resolution.c"
#include "../../Range/Compiler/C/macros.c"
#include "../../Range/Compiler/C/typing.c"
#include "../../Range/Compiler/C/evaluator.c"
#include "../../Range/Compiler/C/codegen.c"
#include "../../Range/Compiler/C/gpu.c"
#include "../../Range/Compiler/C/compiler.c"

/* A source for a test to hand to the compiler, which reads no file in C. */
__attribute__((unused)) static char *readFile(const char *path, size_t *size)
{
    FILE *stream = fopen(path, "rb");
    if (!stream) return NULL;
    fseek(stream, 0, SEEK_END);
    long length = ftell(stream);
    rewind(stream);
    char *text = length < 0 ? NULL : malloc((size_t)length + 1);
    if (text && fread(text, 1, (size_t)length, stream) != (size_t)length) { free(text); text = NULL; }
    fclose(stream);
    if (text) { text[length] = '\0'; *size = (size_t)length; }
    return text;
}
