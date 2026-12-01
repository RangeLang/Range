/* What each name in a source is, as the parser read it: the compiler's own
 * account of a file, for an editor to colour. `compiler --tokens file`
 * writes one line per name:
 *
 *     line column length role [declaration]
 *
 * with lines and columns from 1, as diagnostics count them, and roles in the
 * Language Server Protocol's words: type, typeParameter, enumMember,
 * function, method, property, variable, parameter, decorator for a macro
 * application such as `@flat`, macro for a macro's declaration and a splice
 * such as `#target`, and label for an argument's label. Keywords, literals and comments are the lexer's alone,
 * so an editor colours them without asking.
 *
 * It walks the parsed tree only, before resolution: a name is what its
 * place in the grammar makes it. A node a desugaring wrote has no text of
 * its own, so a name is written only where the source spells it. */
#include "tokens.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    FILE *output;
    const char *source;
    size_t length;
    size_t *lines; /* the offset each line starts at, from line 1 */
    size_t lineCount;
} Tokens;

static int nameByte(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

static size_t offsetOf(const Tokens *tokens, int line, int column)
{
    if (line < 1 || (size_t)line > tokens->lineCount || column < 1) return tokens->length;
    size_t offset = tokens->lines[line - 1] + (size_t)(column - 1);
    return offset < tokens->length ? offset : tokens->length;
}

static void positionOf(const Tokens *tokens, size_t offset, size_t *line, size_t *column)
{
    size_t low = 0, high = tokens->lineCount;
    while (high - low > 1) {
        size_t middle = (low + high) / 2;
        if (tokens->lines[middle] <= offset) low = middle; else high = middle;
    }
    *line = low + 1;
    *column = offset - tokens->lines[low] + 1;
}

static size_t skipSpace(const Tokens *tokens, size_t at)
{
    while (at < tokens->length) {
        char c = tokens->source[at];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { at += 1; continue; }
        if (c == '/' && at + 1 < tokens->length && tokens->source[at + 1] == '/') {
            while (at < tokens->length && tokens->source[at] != '\n') at += 1;
            continue;
        }
        break;
    }
    return at;
}

static int wordAt(const Tokens *tokens, size_t at, const char *word)
{
    size_t width = strlen(word);
    return at + width <= tokens->length && memcmp(tokens->source + at, word, width) == 0
        && (at + width == tokens->length || !nameByte(tokens->source[at + width]));
}

/* From where a node starts to its name: past a declaring word, and past the
 * sign that leads a macro application, a member, a case, a splice or a
 * binding. */
static size_t nameFrom(const Tokens *tokens, size_t at)
{
    static const char *const words[] = {"let", "state", "derived", "binding", "macro", "enum", "case", NULL};
    for (size_t i = 0; words[i]; ++i)
        if (wordAt(tokens, at, words[i])) { at = skipSpace(tokens, at + strlen(words[i])); break; }
    if (at < tokens->length && strchr("@.#$", tokens->source[at])) at = skipSpace(tokens, at + 1);
    return at;
}

/* Writes the name if the source spells it at `at`. */
static void emit(const Tokens *tokens, size_t at, const char *name, const char *role, int declaration)
{
    if (!name || !*name || at >= tokens->length) return;
    size_t width = 0;
    if (name[0] == '@' || name[0] == '#') width = 1; /* the sign of a macro or a splice */
    else while (name[width] && nameByte(name[width])) width += 1;
    /* A desugaring's own names, as "for index", are spelled nowhere. */
    if (name[width] && name[width] != '.' && name[0] != '@' && name[0] != '#') return;
    if (!width || at + width > tokens->length || memcmp(tokens->source + at, name, width) != 0) return;
    if (width > 1 && at + width < tokens->length && nameByte(tokens->source[at + width])) return;
    if (width == 1 && nameByte(name[0]) && at + 1 < tokens->length && nameByte(tokens->source[at + 1])) return;
    size_t line, column;
    positionOf(tokens, at, &line, &column);
    fprintf(tokens->output, "%zu %zu %zu %s%s\n", line, column, width, role, declaration ? " declaration" : "");
}

static void emitNode(const Tokens *tokens, const RangeNode *node, const char *role, int declaration)
{
    emit(tokens, nameFrom(tokens, offsetOf(tokens, node->line, node->column)), node->name, role, declaration);
}

static const char *nameRole(const char *name)
{
    return name && name[0] >= 'A' && name[0] <= 'Z' ? "type" : "variable";
}

/* A type written as text on a declaration, from its first byte: `Float`,
 * `@integer`, `Outer.Inner`. */
static void emitTypeText(const Tokens *tokens, size_t at, const char *typeName)
{
    if (!typeName || at >= tokens->length) return;
    at = skipSpace(tokens, at);
    if (at < tokens->length && tokens->source[at] == '@') {
        emit(tokens, at, "@", "decorator", 0);
        emit(tokens, skipSpace(tokens, at + 1), typeName, "decorator", 0);
        return;
    }
    const char *part = typeName;
    /* `let command: argument(at: 1)` reads as a type applied; it is a call. */
    if (typeName[0] >= 'a' && typeName[0] <= 'z') {
        if (!strcmp(typeName, "true") || !strcmp(typeName, "false")) return;
        size_t after = skipSpace(tokens, at + strlen(typeName));
        emit(tokens, at, typeName, after < tokens->length && tokens->source[after] == '(' ? "function" : "variable", 0);
        return;
    }
    while (*part) {
        emit(tokens, at, part, "type", 0);
        size_t width = 0;
        while (part[width] && part[width] != '.') width += 1;
        if (!part[width]) break;
        at = skipSpace(tokens, at + width);
        if (at >= tokens->length || tokens->source[at] != '.') break;
        at = skipSpace(tokens, at + 1);
        part += width + 1;
    }
}

static void walk(const Tokens *tokens, const RangeNode *node, const RangeNode *owner);

static void walkChildren(const Tokens *tokens, const RangeNode *node, const RangeNode *owner)
{
    walk(tokens, node->annotations, owner);
    walk(tokens, node->generics, owner);
    walk(tokens, node->a, owner);
    walk(tokens, node->b, owner);
    walk(tokens, node->c, owner);
    for (size_t i = 0; i < node->itemCount; ++i) walk(tokens, node->items[i], owner);
}

static int typeOwner(const RangeNode *owner)
{
    return owner && (owner->kind == RangeNodeConstruct || owner->kind == RangeNodeEnum
                     || owner->kind == RangeNodeExtension);
}

static void walk(const Tokens *tokens, const RangeNode *node, const RangeNode *owner)
{
    if (!node) return;
    switch (node->kind) {
    case RangeNodeConstruct:
    case RangeNodeEnum:
        emitNode(tokens, node, "type", 1);
        walkChildren(tokens, node, node);
        return;
    case RangeNodeExtension:
        walkChildren(tokens, node, node);
        return;
    case RangeNodeFunction:
        emitNode(tokens, node, typeOwner(owner) ? "method" : "function", 1);
        walkChildren(tokens, node, node);
        return;
    case RangeNodeMacro:
        emitNode(tokens, node, "macro", 1);
        walkChildren(tokens, node, node);
        return;
    case RangeNodeEnumCase:
        emitNode(tokens, node, "enumMember", 1);
        for (size_t i = 0; i < node->itemCount; ++i) {
            const RangeNode *field = node->items[i];
            emitTypeText(tokens, field->rhsStart, field->typeName);
            walk(tokens, field->generics, owner);
        }
        return;
    case RangeNodeLet:
    case RangeNodeState:
    case RangeNodeDerived:
    case RangeNodeBinding:
        emitNode(tokens, node, typeOwner(owner) ? "property" : "variable", 1);
        if (node->typeName) emitTypeText(tokens, node->rhsStart, node->typeName);
        walk(tokens, node->annotations, owner);
        walk(tokens, node->c, owner);
        walk(tokens, node->generics, owner);
        walk(tokens, node->a, owner);
        walk(tokens, node->b, owner);
        for (size_t i = 0; i < node->itemCount; ++i) walk(tokens, node->items[i], owner);
        return;
    case RangeNodeParameter:
        emitNode(tokens, node, "parameter", 1);
        if (node->b && node->b->kind == RangeNodeName && node->b->name)
            emitTypeText(tokens, node->rhsStart, node->b->name);
        if (node->b) walk(tokens, node->b->generics, owner);
        if (node->b && node->b->kind != RangeNodeName) walk(tokens, node->b, owner);
        walk(tokens, node->c, owner);
        for (size_t i = 0; i < node->itemCount; ++i) walk(tokens, node->items[i], owner);
        return;
    case RangeNodeTypeParameter:
        emitNode(tokens, node, "typeParameter", 1);
        walk(tokens, node->a, owner);
        return;
    case RangeNodeAttribute:
        if (node->name) {
            size_t at = offsetOf(tokens, node->line, node->column);
            if (at < tokens->length && tokens->source[at] == '@') emit(tokens, at, "@", "decorator", 0);
            emitNode(tokens, node, "decorator", 0);
        }
        walkChildren(tokens, node, owner);
        return;
    case RangeNodeEnvironment: {
        size_t at = offsetOf(tokens, node->line, node->column);
        if (at < tokens->length && tokens->source[at] == '#') emit(tokens, at, "#", "macro", 0);
        emitNode(tokens, node, "macro", 0);
        walkChildren(tokens, node, owner);
        return;
    }
    case RangeNodeArgument:
        if (node->name) emitNode(tokens, node, "label", 0);
        walkChildren(tokens, node, owner);
        return;
    case RangeNodeCall:
        if (node->a && node->a->kind == RangeNodeName) {
            emitNode(tokens, node->a, nameRole(node->a->name)[0] == 't' ? "type" : "function", 0);
            walk(tokens, node->a->generics, owner);
        } else if (node->a && node->a->kind == RangeNodeMemberAccess) {
            emitNode(tokens, node->a, "method", 0);
            walk(tokens, node->a->a, owner);
            walk(tokens, node->a->generics, owner);
        } else walk(tokens, node->a, owner);
        walk(tokens, node->generics, owner);
        walk(tokens, node->b, owner);
        walk(tokens, node->c, owner);
        for (size_t i = 0; i < node->itemCount; ++i) walk(tokens, node->items[i], owner);
        return;
    case RangeNodeMemberAccess:
        emitNode(tokens, node, "property", 0);
        walkChildren(tokens, node, owner);
        return;
    case RangeNodeCase:
        emitNode(tokens, node, "enumMember", 0);
        walkChildren(tokens, node, owner);
        return;
    case RangeNodeName:
        /* true and false are the lexer's words, as literals are. */
        if (node->flags & RangeFlagMacroType) {
            /* `@integer` as a type or a constraint. */
            size_t at = offsetOf(tokens, node->line, node->column);
            if (at < tokens->length && tokens->source[at] == '@') emit(tokens, at, "@", "decorator", 0);
            emitNode(tokens, node, "decorator", 0);
        } else if (node->name && strcmp(node->name, "true") && strcmp(node->name, "false"))
            emitNode(tokens, node, nameRole(node->name), 0);
        walkChildren(tokens, node, owner);
        return;
    default:
        walkChildren(tokens, node, owner);
        return;
    }
}

int rangeWriteTokens(FILE *output, const RangeNode *unit, const char *source, size_t length)
{
    Tokens tokens = {.output = output, .source = source, .length = length};
    size_t capacity = 64;
    tokens.lines = malloc(capacity * sizeof(*tokens.lines));
    if (!tokens.lines) return 0;
    tokens.lines[tokens.lineCount++] = 0;
    for (size_t at = 0; at < length; ++at) {
        if (source[at] != '\n') continue;
        if (tokens.lineCount == capacity) {
            capacity *= 2;
            size_t *grown = realloc(tokens.lines, capacity * sizeof(*tokens.lines));
            if (!grown) { free(tokens.lines); return 0; }
            tokens.lines = grown;
        }
        tokens.lines[tokens.lineCount++] = at + 1;
    }
    walk(&tokens, unit, NULL);
    free(tokens.lines);
    return 1;
}
