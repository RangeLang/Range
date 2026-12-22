#include "parser.h"
#include <errno.h>
#include <ctype.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Binary operator precedence, loosest first: `|` (or), `&` (and), the
 * comparisons, `..<`, then arithmetic; the prefix `!` and `-` bind tightest.
 * Parentheses only override it. A branch's condition joins its case
 * tests with the same `&` and `|`. `..<` forms an interval below arithmetic
 * and above comparison, and does not chain. */
static const char *const RANGE_PRECEDENCE[][7] = {
    {"|", NULL},
    {"&", NULL},
    {"=", "!=", "<", ">", "<=", ">=", NULL},
    {"..<", NULL},
    {"+", "-", NULL},
    {"*", "/", "%", NULL}
};
#define RANGE_PRECEDENCE_LEVELS \
    ((int)(sizeof(RANGE_PRECEDENCE) / sizeof(RANGE_PRECEDENCE[0])))
/* The level of the comparisons, of `..<`, and of arithmetic: a `for`
 * sequence is read at it, so it ends before `&` and `|`. */
#define RANGE_COMPARISON_LEVEL 2
#define RANGE_INTERVAL_LEVEL 3
#define RANGE_ARITHMETIC_LEVEL 4

static void parserFail(RangeParser *parser, const RangeToken *token,
                       const char *format, ...)
{
    if (parser->failed) return;
    char detail[384];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(detail, sizeof(detail), format, arguments);
    va_end(arguments);
    snprintf(parser->error, sizeof(parser->error), "%s:%d:%d: %s",
             parser->path, token->line, token->column, detail);
    parser->failed = 1;
}

/* Fails at a parsed node's position. */
static void parserFailAt(RangeParser *parser, const RangeNode *node, const char *format, ...)
{
    if (parser->failed) return;
    char detail[384];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(detail, sizeof(detail), format, arguments);
    va_end(arguments);
    snprintf(parser->error, sizeof(parser->error), "%s:%d:%d: %s",
             parser->path, node->line, node->column, detail);
    parser->failed = 1;
}

static void parserAdvance(RangeParser *parser)
{
    if (parser->failed) return;
    parser->previousEnd = parser->current.offset + parser->current.length;
    if (parser->hasAhead) {
        parser->current = parser->ahead;
        parser->hasAhead = 0;
        return;
    }
    if (!rangeLexerNext(&parser->lexer, &parser->current)) {
        snprintf(parser->error, sizeof(parser->error), "%s", parser->lexer.error);
        parser->failed = 1;
    }
}

static const RangeToken *parserPeek(RangeParser *parser)
{
    if (!parser->hasAhead) {
        RangeToken saved = parser->current;
        if (!rangeLexerNext(&parser->lexer, &parser->ahead)) {
            snprintf(parser->error, sizeof(parser->error), "%s", parser->lexer.error);
            parser->failed = 1;
        }
        parser->hasAhead = 1;
        parser->current = saved;
    }
    return &parser->ahead;
}

static int parserAt(RangeParser *parser, const char *text)
{
    return !parser->failed && rangeTokenIs(&parser->current, text);
}

static int parserAtKind(RangeParser *parser, RangeTokenKind kind)
{
    return !parser->failed && parser->current.kind == kind;
}

/* Items of a list are separated by `,`, with none after the last: after an
 * item, the list closes or a comma and another item follow. */
static void parseSeparator(RangeParser *parser, const char *close, const char *what)
{
    if (parser->failed || rangeTokenIs(&parser->current, close)) return;
    if (!rangeTokenIs(&parser->current, ",")) {
        parserFail(parser, &parser->current, "expected ',' between %s or '%s', found '%.*s'",
                   what, close, (int)parser->current.length, parser->current.text);
        return;
    }
    parserAdvance(parser);
    if (rangeTokenIs(&parser->current, close))
        parserFail(parser, &parser->current, "no ',' after the last of the %s", what);
}

/* True when a line break stands before the current token. */
static int newlineBefore(const RangeParser *parser)
{
    for (size_t at = parser->previousEnd; at < parser->current.offset; ++at)
        if (parser->source[at] == '\n') return 1;
    return 0;
}

/* Statements on one line are separated by `;`, and so are declarations:
 * `let held: a;  a: b`. Called before each one after the first of a body. */
static void parseLineSeparator(RangeParser *parser, const char *what)
{
    if (parser->failed) return;
    if (parserAt(parser, ";")) {
        RangeToken separator = parser->current;
        parserAdvance(parser);
        if (parser->failed) return;
        if (parserAt(parser, "}") || parserAtKind(parser, RangeTokenEnd) || parser->current.line != separator.line)
            parserFail(parser, &separator, "';' separates two %s on one line; none follows it", what);
        return;
    }
    if (parserAt(parser, "}") || parserAtKind(parser, RangeTokenEnd) || newlineBefore(parser)) return;
    if (parserAt(parser, "->")) {
        parserFail(parser, &parser->current, "a branch is a statement and its condition starts it; found '->' after a value");
        return;
    }
    parserFail(parser, &parser->current, "%s on one line are separated by ';'", what);
}

static void parserExpect(RangeParser *parser, const char *text)
{
    if (parser->failed) return;
    if (!rangeTokenIs(&parser->current, text)) {
        parserFail(parser, &parser->current, "expected '%s', found '%.*s'",
                   text, (int)parser->current.length, parser->current.text);
        return;
    }
    parserAdvance(parser);
}

static const char *parserExpectName(RangeParser *parser);
static RangeNode *parserNode(RangeParser *parser, RangeNodeKind kind);

/* The name after `#`. In a macro, `#` with the type the macro is for, as
 * `#Construct` in `macro app: Construct`, is the declaration the macro is
 * attached to: the one thing a macro is given, named by what it is. */
static const char *parserSpliceName(RangeParser *parser)
{
    RangeToken at = parser->current;
    const char *name = parserExpectName(parser);
    if (!name || !parser->macroTarget) return name;
    if (!strcmp(name, parser->macroTarget)) return rangeArenaIntern(parser->arena, "target", 6);
    if (!strcmp(name, "target"))
        parserFail(parser, &at, "'#target' is written '#%s' here: # with the type a macro is for is the declaration it is attached to",
                   parser->macroTarget);
    return name;
}

/* A member's name, or in #graph a macro local holding it: `let #name: T`
 * stands for a member named by the text #name holds when the block is
 * emitted. The splice waits in the member's annotations, where the macro's
 * typing finds it, and its name is written with the # until then. */
static const char *parserExpectMemberName(RangeParser *parser, RangeNode *member)
{
    if (!parser->failed && parserAt(parser, "#") && parserPeek(parser)->kind == RangeTokenName) {
        RangeNode *splice = parserNode(parser, RangeNodeEnvironment);
        parserAdvance(parser);
        splice->name = parserSpliceName(parser);
        if (parserAt(parser, ".")) {
            RangeNode *field = parserNode(parser, RangeNodeMemberAccess);
            parserAdvance(parser);
            field->a = splice;
            field->name = parserExpectName(parser);
            splice = field;
        }
        member->annotations = splice;
        char text[256];
        snprintf(text, sizeof(text), "#%s", splice->name);
        return rangeArenaIntern(parser->arena, text, strlen(text));
    }
    return parserExpectName(parser);
}

static const char *parserExpectName(RangeParser *parser)
{
    if (parser->failed) return "";
    if (parser->current.kind != RangeTokenName) {
        parserFail(parser, &parser->current, "expected a name, found '%.*s'",
                   (int)parser->current.length, parser->current.text);
        return "";
    }
    const char *name = rangeArenaIntern(parser->arena, parser->current.text,
                                        parser->current.length);
    parserAdvance(parser);
    return name;
}

static RangeNode *parserNode(RangeParser *parser, RangeNodeKind kind)
{
    return rangeNodeCreate(parser->arena, kind, parser->path,
                           parser->current.line, parser->current.column);
}

static RangeNode *parseExpression(RangeParser *parser, int level);
static RangeNode *parseFunction(RangeParser *parser, RangeNode *attributes,
                                const char *receiver);
static RangeNode *parseBlock(RangeParser *parser);
static int declarationWord(RangeParser *parser);
static RangeNode *parseWorded(RangeParser *parser, int word, RangeNode *attributes, const char *receiver);
static void failBareDeclaration(RangeParser *parser);
static RangeNode *parseStatement(RangeParser *parser);
static void parseArgumentList(RangeParser *parser, RangeNode *owner);
static RangeNode *parseGenericArguments(RangeParser *parser, int typePosition);
static RangeNode *parseGenericMembers(RangeParser *parser);
static int parseDeclaration(RangeParser *parser, RangeNode *owner);
static RangeNode *parseConstruct(RangeParser *parser, RangeNode *attributes);
static RangeNode *parseEnum(RangeParser *parser, RangeNode *attributes);
static void fixedValues(RangeParser *parser, RangeNode *node);

/* ---- types ---------------------------------------------------------- */

/* Reads a type position, returning the interned name and setting *many when
 * the position is a collection. An empty name means an untyped @many. Any other
 * @name is a macro type: declarations that applied that macro. */
static const char *parseTypeName(RangeParser *parser, int *flags, RangeNode **generics);
static const char *parseNominal(RangeParser *parser, int *flags, RangeNode **generics);

/* The message for a function type where only a value's type may stand. */
static const char *const RANGE_STORED_FUNCTION =
    "a function type is only a parameter's type: a closure runs only while the call it is passed to runs, "
    "so it is not stored, returned, or held in a value";

/* `(Element) -> Bool`, `(Result, Element) -> Result`, `() -> Bool`: always
 * parenthesized, with the result after `->`; `-> Void` for none. The type
 * is named "->", flagged RangeFlagFunction; its generics block holds one
 * argument per parameter type and the result as its a. A function type's
 * parameters and result are values: closures neither take nor return
 * closures. */
static const char *parseFunctionType(RangeParser *parser, int *flags, RangeNode **generics)
{
    RangeNode *shape = parserNode(parser, RangeNodeBlock);
    shape->name = "functionType";
    int outer = parser->functionTypes;
    parser->functionTypes = 0;
    parserExpect(parser, "(");
    while (!parser->failed && !parserAt(parser, ")")) {
        if (parserAt(parser, "(")) {
            parserFail(parser, &parser->current, "a function type's parameters are values: a closure does not take a closure");
            break;
        }
        RangeNode *argument = parserNode(parser, RangeNodeArgument);
        argument->a = parserNode(parser, RangeNodeName);
        argument->a->name = parseTypeName(parser, &argument->a->flags, &argument->a->generics);
        rangeNodeAppend(parser->arena, shape, argument);
        parseSeparator(parser, ")", "parameter types");
    }
    parserExpect(parser, ")");
    if (!parser->failed && !parserAt(parser, "->"))
        parserFail(parser, &parser->current, "a function type names its result after '->', as in (Element) -> Bool; "
                   "write -> Void for a closure that returns nothing");
    parserAdvance(parser);
    if (!parser->failed && parserAt(parser, "("))
        parserFail(parser, &parser->current, "a function type's result is a value: a closure does not return a closure");
    shape->a = parserNode(parser, RangeNodeName);
    shape->a->name = parseTypeName(parser, &shape->a->flags, &shape->a->generics);
    parser->functionTypes = outer;
    *flags |= RangeFlagFunction;
    *generics = shape;
    return rangeArenaIntern(parser->arena, "->", 2);
}

static const char *parseTypeName(RangeParser *parser, int *flags, RangeNode **generics)
{
    *flags = 0;
    if (parserAt(parser, "(")) {
        if (!parser->functionTypes) {
            parserFail(parser, &parser->current, "%s", RANGE_STORED_FUNCTION);
            return "";
        }
        return parseFunctionType(parser, flags, generics);
    }
    if (parserAt(parser, "@")) {
        const RangeToken *ahead = parserPeek(parser);
        if (rangeTokenIs(ahead, "many")) {
            parserAdvance(parser);
            parserAdvance(parser);
            *flags |= RangeFlagMany;
            if (parser->current.kind != RangeTokenName) return "";
        } else if (ahead->kind == RangeTokenName) {
            parserAdvance(parser);
            const char *name = parserExpectName(parser);
            *flags |= RangeFlagMacroType;
            if (parserAt(parser, "?")) { parserAdvance(parser); *flags |= RangeFlagOptional; }
            return name;
        }
    }
    const char *name = parseNominal(parser, flags, generics);
    if (parserAt(parser, "|")) {
        parserFail(parser, &parser->current, "a type is a single name, not several joined by '|'; "
                   "related: an enum's cases are its alternatives");
        return name;
    }
    /* A parameter typed `Element -> Bool` means a function type without its
     * parentheses; a macro's `: Target -> Result` is not a parameter. */
    if (!parser->failed && parser->functionTypes && parserAt(parser, "->")) {
        RangeToken at = parser->current;
        parserAdvance(parser);
        const char *result = parser->current.kind == RangeTokenName
            ? rangeArenaIntern(parser->arena, parser->current.text, parser->current.length) : "Result";
        parserFail(parser, &at, "a function type puts its parameter types in parentheses: write (%s) -> %s", name, result);
    }
    return name;
}

/* A declared type as written: its name, its generic arguments, and `?`. */
static const char *parseNominal(RangeParser *parser, int *flags, RangeNode **generics)
{
    const char *name = parserExpectName(parser);
    /* A nested declaration is named through its owners: Outer.Inner. */
    while (parserAt(parser, ".") && parserPeek(parser)->kind == RangeTokenName) {
        parserAdvance(parser);
        const char *inner = parserExpectName(parser);
        size_t length = strlen(name) + strlen(inner) + 2;
        char *path = rangeArenaAllocate(parser->arena, length);
        snprintf(path, length, "%s.%s", name, inner);
        name = path;
    }
    if (parserAt(parser, "<")) *generics = parseGenericArguments(parser, 1);
    if (parserAt(parser, "?")) { parserAdvance(parser); *flags |= RangeFlagOptional; }
    return name;
}

/* `let f: (Int) -> Bool` and `state f: (Int) -> Bool`: a stored closure. */
static int rejectStoredFunctionType(RangeParser *parser)
{
    if (parser->failed || !parserAt(parser, "(")) return 0;
    RangeParser probe = *parser;
    int depth = 0;
    do {
        if (parserAt(&probe, "(")) ++depth;
        else if (parserAt(&probe, ")")) --depth;
        parserAdvance(&probe);
    } while (depth > 0 && !probe.failed && probe.current.kind != RangeTokenEnd);
    if (probe.failed || !parserAt(&probe, "->")) return 0;
    parserFail(parser, &parser->current, "%s", RANGE_STORED_FUNCTION);
    return 1;
}

/* ---- attributes ------------------------------------------------------ */

static int startsClosure(RangeParser *parser);
static int declares(const RangeParser *parser, int operators);

/* `+ { let other: Money;  return … }` on a line of its own declares an
 * operator: it does not carry on the line before it. */
static int operatorLine(const RangeParser *parser)
{
    if (parser->current.kind != RangeTokenSymbol) return 0;
    int fresh = 0;
    for (size_t at = parser->previousEnd; !fresh && at < parser->current.offset; ++at) fresh = parser->source[at] == '\n';
    return fresh && declares(parser, 1);
}

/* True when the current token opens a type position rather than an inferred
 * initialiser. `let x: Int(0)` is typed; `let m: #target.members.filter(...)` and
 * `let author: "George"` place the initialising expression in that position. */
static int atTypePosition(RangeParser *parser)
{
    if (parser->current.kind == RangeTokenName) {
        // `let s: bag.snapshot()` and `let n: a + 1` are expressions; a `<`
        // after the name stays a generic list, as in `Array<Int>`.
        static const char *const expression[] = {".", "+", "-", "*", "/", "%", "=", "!=", "<=", ">=", "&", "|", ">", NULL};
        const RangeToken *ahead = parserPeek(parser);
        RangeParser next = *parser;
        parserAdvance(&next);
        if (operatorLine(&next)) return 1;
        for (size_t i = 0; expression[i]; ++i) if (rangeTokenIs(ahead, expression[i])) return 0;
        // `let v: Int(2) + 1` and `let v: f(n: 1) = 1` are expressions: skip
        // the name, any generic list and argument list, and look for an
        // operator after them.
        RangeParser probe = *parser;
        parserAdvance(&probe);
        const char *const groups[][2] = {{"<", ">"}, {"(", ")"}};
        for (size_t g = 0; g < 2; ++g) {
            if (!parserAt(&probe, groups[g][0])) continue;
            int depth = 0;
            do {
                if (parserAt(&probe, groups[g][0])) ++depth;
                else if (parserAt(&probe, groups[g][1])) --depth;
                // A `<` that never closes before a brace is a comparison.
                else if (g == 0 && (parserAt(&probe, "{") || parserAt(&probe, "}"))) return 1;
                parserAdvance(&probe);
            } while (depth > 0 && !probe.failed && probe.current.kind != RangeTokenEnd);
            if (depth > 0) return 1;
        }
        if (operatorLine(&probe)) return 1;
        for (size_t i = 0; expression[i]; ++i) if (parserAt(&probe, expression[i])) return 0;
        if (parserAt(&probe, "<") || parserAt(&probe, "..<")) return 0;
        // `let n: count { x in x > 2 }` calls count with a trailing closure.
        if (parserAt(&probe, "{") && !newlineBefore(&probe)) return 0;
        if (startsClosure(&probe)) return 0;
        // `let none: Int?.absent` is a case of the optional type.
        if (parserAt(&probe, "?") && rangeTokenIs(parserPeek(&probe), ".")) return 0;
        return 1;
    }
    if (!parserAt(parser, "@")) return 0;
    return parserPeek(parser)->kind == RangeTokenName;
}

static RangeNode *parseTrailingList(RangeParser *parser);

static RangeNode *parseAttributes(RangeParser *parser)
{
    RangeNode *list = parser->leading ? parser->leading : parserNode(parser, RangeNodeAttribute);
    parser->leading = NULL;
    while (parserAt(parser, "@")) {
        RangeNode *attribute = parserNode(parser, RangeNodeAttribute);
        parserAdvance(parser);
        attribute->name = parserExpectName(parser);
        if (strcmp(attribute->name, "syntax") == 0) {
            parserFail(parser, &parser->current, "@syntax is deferred; structural syntax is defined in C");
            return list;
        } else if (!strcmp(attribute->name,"literal") && parserAt(parser,"{")) {
            RangeNode *argument = parserNode(parser,RangeNodeArgument);
            argument->flags |= RangeFlagImplicit;
            argument->a = parseTrailingList(parser);
            rangeNodeAppend(parser->arena,attribute,argument);
        } else if (strcmp(attribute->name, "builtin") == 0
                   && (parserAt(parser, "<") || parserAt(parser, "("))) {
            /* The declaration's own name selects the compiler primitive. */
            parserFail(parser, &parser->current, "@builtin takes no arguments; the declaration name selects the primitive");
            return list;
        } else {
            if (parserAt(parser, "<")) attribute->generics = parseGenericArguments(parser, 0);
            if (parserAt(parser, "(")) parseArgumentList(parser, attribute);
        }
        rangeNodeAppend(parser->arena, list, attribute);
        if (parser->failed) break;
    }
    return list;
}

static int attributesContain(const RangeNode *attributes, const char *name)
{
    for (size_t index = 0; index < attributes->itemCount; ++index) {
        if (strcmp(attributes->items[index]->name, name) == 0) return 1;
    }
    return 0;
}

/* A bare `@environment` last in the list: no generics or arguments. */
static int environmentAttribute(const RangeNode *attributes)
{
    const RangeNode *last = attributes && attributes->itemCount ? attributes->items[attributes->itemCount - 1] : NULL;
    return last && !strcmp(last->name, "environment") && !last->itemCount && !last->generics;
}

/* ---- expressions ----------------------------------------------------- */

/* The declaring keyword is the node kind: let, state, derived, or binding. */
static int valueDeclarationKind(RangeParser *parser, RangeNodeKind *kind)
{
    if (parserAt(parser, "let")) *kind = RangeNodeLet;
    else if (parserAt(parser, "state")) *kind = RangeNodeState;
    else if (parserAt(parser, "derived")) *kind = RangeNodeDerived;
    else if (parserAt(parser, "binding")) *kind = RangeNodeBinding;
    else return 0;
    return 1;
}

/* Both readers use the same literal storage and escape alphabet. */
long compilerInteger(RangeNode *node)
{
    const char *text = node->name;
    int hex = text[0] == '0' && text[1] == 'x';
    errno = 0;
    node->integer = strtoll(text + (hex ? 2 : 0), NULL, hex ? 16 : 10);
    return errno != ERANGE && strlen(text) < 64;
}

static int decodeEscape(char escaped, char *decoded)
{
    switch (escaped) {
    case 'n': *decoded = '\n'; break;
    case 't': *decoded = '\t'; break;
    case '0': *decoded = '\0'; break;
    case '\\': case '"': *decoded = escaped; break;
    default: return 0;
    }
    return 1;
}

static RangeNode *parseString(RangeParser *parser)
{
    RangeNode *node = parserNode(parser, RangeNodeString);
    RangeToken token = parser->current;
    parserAdvance(parser);
    /* The quoted source spelling selects the literal's Core construct. */
    node->spanStart = token.offset;
    node->spanEnd = token.offset + token.length;

    const char *source = parser->source;
    size_t cursor = token.bodyStart;
    /* Preserve every byte, including literals larger than a diagnostic buffer. */
    char *literal = rangeArenaAllocate(parser->arena, token.bodyEnd - token.bodyStart + 1);
    size_t literalLength = 0;

    while (cursor < token.bodyEnd) {
        char c = source[cursor];
        if (c == '\\' && cursor + 1 < token.bodyEnd) {
            char escaped = source[cursor + 1];
            if (escaped == '(') {
                if (literalLength) {
                    RangeNode *part = parserNode(parser, RangeNodeStringPart);
                    part->flags = RangeFlagLiteral;
                    part->name = rangeArenaIntern(parser->arena, literal, literalLength);
                    part->integer = (long long)literalLength;
                    rangeNodeAppend(parser->arena, node, part);
                    literalLength = 0;
                }
                size_t start = cursor + 2;
                size_t scan = start;
                int depth = 0;
                while (scan < token.bodyEnd) {
                    char inner = source[scan];
                    if (inner == '(') depth += 1;
                    else if (inner == ')') { if (depth == 0) break; depth -= 1; }
                    else if (inner == '"') {
                        scan += 1;
                        while (scan < token.bodyEnd && source[scan] != '"') {
                            if (source[scan] == '\\') scan += 1;
                            scan += 1;
                        }
                    }
                    scan += 1;
                }
                RangeParser inner;
                memset(&inner, 0, sizeof(inner));
                inner.arena = parser->arena;
                inner.path = parser->path;
                inner.source = parser->source;
                inner.macroTarget = parser->macroTarget;
                rangeLexerInit(&inner.lexer, parser->path, parser->source,
                               start, scan, token.line);
                parserAdvance(&inner);
                RangeNode *expression = parseExpression(&inner, 0);
                if (!inner.failed && inner.current.kind != RangeTokenEnd) {
                    parserFail(&inner, &inner.current, "trailing tokens in interpolation");
                }
                if (inner.failed) {
                    snprintf(parser->error, sizeof(parser->error), "%s", inner.error);
                    parser->failed = 1;
                    return node;
                }
                RangeNode *part = parserNode(parser, RangeNodeStringPart);
                part->a = expression;
                rangeNodeAppend(parser->arena, node, part);
                cursor = scan + 1;
                continue;
            }
            char decoded;
            if (!decodeEscape(escaped, &decoded)) {
                parserFail(parser, &token, "unknown string escape '\\%c'", escaped);
                return node;
            }
            literal[literalLength++] = decoded;
            cursor += 2;
            continue;
        }
        literal[literalLength++] = c;
        cursor += 1;
    }
    if (literalLength || node->itemCount == 0) {
        RangeNode *part = parserNode(parser, RangeNodeStringPart);
        part->flags = RangeFlagLiteral;
        part->name = rangeArenaIntern(parser->arena, literal, literalLength);
        part->integer = (long long)literalLength;
        rangeNodeAppend(parser->arena, node, part);
    }
    return node;
}

/* A case test's argument that is not a value: `let name` binds the payload
 * field to name, in the arm or filter that receives it; `_` ignores it.
 * Returns NULL for any other argument. */
static RangeNode *parseArgumentPattern(RangeParser *parser)
{
    if (parserAt(parser, "_") && (rangeTokenIs(parserPeek(parser), ",") || rangeTokenIs(parserPeek(parser), ")"))) {
        RangeNode *pattern = parserNode(parser, RangeNodePattern);
        pattern->integer = RangePatternAny;
        parserAdvance(parser);
        return pattern;
    }
    if (!parserAt(parser, "let")) return NULL;
    RangeToken at = parser->current;
    RangeNode *pattern = parserNode(parser, RangeNodePattern);
    parserAdvance(parser);
    RangeNode *binding = parserNode(parser, RangeNodeLet);
    binding->name = parserExpectName(parser);
    pattern->integer = RangePatternBind;
    pattern->a = binding;
    if (parser->failed) return pattern;
    if (parser->negated)
        parserFail(parser, &at, "a negated test binds nothing; 'let %s' is under a negation", binding->name);
    else if (!parser->bindings)
        parserFail(parser, &at, "'let %s' binds a name only in the condition of a branch", binding->name);
    else rangeNodeAppend(parser->arena, parser->bindings, binding);
    return pattern;
}

static void parseArgumentList(RangeParser *parser, RangeNode *owner)
{
    int outerGenericDepth = parser->genericDepth;
    int outerLoop = parser->loopHead;
    parser->loopHead = 0;
    int pattern = parser->pattern;
    parser->genericDepth = 0;
    parser->pattern = 0;
    parserExpect(parser, "(");
    while (!parser->failed && !parserAt(parser, ")")) {
        RangeNode *argument = parserNode(parser, RangeNodeArgument);
        if (parser->current.kind == RangeTokenName
            && rangeTokenIs(parserPeek(parser), ":")) {
            argument->name = parserExpectName(parser);
            parserExpect(parser, ":");
        }
        argument->a = parseArgumentPattern(parser);
        // A case test's payload is tested too: `p = .pair(.on, let n)`.
        // A named slot can also supply the enum for a value.
        // So can the first argument written without its label.
        parser->tested = (pattern || argument->name || !owner->itemCount) && parserAt(parser, ".");
        if (!argument->a) argument->a = parseExpression(parser, 0);
        rangeNodeAppend(parser->arena, owner, argument);
        parseSeparator(parser, ")", "arguments");
    }
    parserExpect(parser, ")");
    parser->genericDepth = outerGenericDepth;
    parser->loopHead = outerLoop;
}

static RangeNode *parseGenericArguments(RangeParser *parser, int typePosition)
{
    RangeNode *list = parserNode(parser, RangeNodeBlock);
    list->name = "genericArguments";
    list->spanStart = parser->current.offset;
    parserExpect(parser, "<");
    if (parserAt(parser, ">")) parserFail(parser, &parser->current, "generic arguments cannot be empty");
    while (!parser->failed && !parserAt(parser, ">")) {
        RangeNode *argument = parserNode(parser, RangeNodeArgument);
        if (typePosition && (parserAt(parser, "@") || (parser->current.kind == RangeTokenName
            && !rangeTokenIs(parserPeek(parser), ":")))) {
            // Positional type arguments, including Array<Array<@member>>.
            argument->a = parserNode(parser, RangeNodeName);
            argument->a->name = parseTypeName(parser, &argument->a->flags, &argument->a->generics);
        } else {
            argument->name = parserExpectName(parser);
            if (strcmp(argument->name, "_") == 0)
                parserFail(parser, &parser->current, "generic arguments require a named label");
            parserExpect(parser, ":");
            parser->genericDepth += 1;
            parser->tested = parserAt(parser, ".");
            argument->a = parseExpression(parser, 0);
            parser->genericDepth -= 1;
        }
        rangeNodeAppend(parser->arena, list, argument);
        parseSeparator(parser, ">", "generic arguments");
    }
    parserExpect(parser, ">");
    list->spanEnd = parser->previousEnd;
    return list;
}

/* Named arguments distinguish specialization from comparisons such as a < b.
 * Look ahead without allocating AST nodes or changing the real lexer state. */
static int startsGenericArguments(RangeParser *parser)
{
    if (!parserAt(parser, "<")) return 0;
    RangeParser probe = *parser;
    parserAdvance(&probe);
    if (parserAt(&probe, ">")) return 1;
    if (probe.current.kind == RangeTokenName && rangeTokenIs(parserPeek(&probe), ":")) {
        // `f<size: 3>(…)` and `Int<bits: 8>.max`; `at < count:` is a
        // comparison: its `<` closes no list before what follows.
        int depth = 1;
        while (depth > 0) {
            if (parserAt(&probe, "<")) ++depth;
            else if (parserAt(&probe, ">")) --depth;
            else if (parserAt(&probe, "{") || parserAt(&probe, "}") || parserAt(&probe, "return")
                     || parserAt(&probe, "break") || parserAt(&probe, "continue") || parserAt(&probe, "@")
                     || probe.current.kind == RangeTokenEnd) return 0;
            parserAdvance(&probe);
            if (probe.failed) return 0;
        }
        return parserAt(&probe, "(") || parserAt(&probe, ".") || parserAt(&probe, ">") || parserAt(&probe, ",")
            || parserAt(&probe, ")") || parserAt(&probe, "?") || parserAt(&probe, "{");
    }
    // Positional arguments, as in `Array<Int>()`: as in Swift, `<` opens a
    // generic list when a matching `>` follows with only type-like tokens
    // inside and `(` or `.` after it, or the `)` or `,` that ends an argument,
    // as in `@wraps(type: Array<Int>)`, where no comparison can end;
    // otherwise it is a comparison.
    int depth = 1;
    while (depth > 0) {
        if (parserAt(&probe, "<")) ++depth;
        else if (parserAt(&probe, ">")) --depth;
        else if (!(probe.current.kind == RangeTokenName || probe.current.kind == RangeTokenInteger
                   || probe.current.kind == RangeTokenFloat
                   || parserAt(&probe, ",") || parserAt(&probe, ".") || parserAt(&probe, "?")
                   || parserAt(&probe, ":") || parserAt(&probe, "@"))) return 0;
        parserAdvance(&probe);
        if (probe.failed) return 0;
    }
    return parserAt(&probe, "(") || parserAt(&probe, ".") || parserAt(&probe, ")") || parserAt(&probe, ",") || parserAt(&probe, "{");
}

/* `{ x in` and `{ a, b in` open a closure; any other `{` is a block. */
static int startsClosure(RangeParser *parser)
{
    if (!parserAt(parser, "{")) return 0;
    RangeParser probe = *parser;
    parserAdvance(&probe);
    while (!probe.failed && probe.current.kind == RangeTokenName && !parserAt(&probe, "in")) {
        parserAdvance(&probe);
        if (parserAt(&probe, "in")) return 1;
        if (!parserAt(&probe, ",")) return 0;
        parserAdvance(&probe);
    }
    return 0;
}

static RangeNode *parseStatement(RangeParser *parser);
static RangeNode *parseValueBlock(RangeParser *parser);
static void rejectComparisonStatement(RangeParser *parser, const RangeNode *expression);

/* The statements of a closure's body, up to its closing brace. */
static RangeNode *parseClosureBody(RangeParser *parser)
{
    RangeNode *body = parserNode(parser, RangeNodeBlock);
    while (!parser->failed && !parserAt(parser, "}") && !parserAtKind(parser, RangeTokenEnd)) {
        if (body->itemCount) parseLineSeparator(parser, "statements");
        if (parser->failed || parserAt(parser, "}")) break;
        parser->closureStatement = 1;
        RangeNode *statement = parseStatement(parser);
        if (statement) rangeNodeAppend(parser->arena, body, statement);
    }
    parser->closureStatement = 0;
    /* `{ x in x > limit }` yields its one comparison; among several
     * statements a comparison is still a mistaken assignment. */
    for (size_t i = 0; body->itemCount > 1 && i < body->itemCount; ++i)
        if (body->items[i]->kind == RangeNodeExpressionStatement) rejectComparisonStatement(parser, body->items[i]->a);
    return body;
}

/* `{ x in body }` and `{ a, b in body }`: the parameters are the closure's
 * items, untyped; their types come from the function type the closure is
 * passed as. The body is a block, its a. */
static RangeNode *parseClosure(RangeParser *parser)
{
    RangeNode *closure = parserNode(parser, RangeNodeClosure);
    parserExpect(parser, "{");
    while (!parser->failed && !parserAt(parser, "in")) {
        RangeNode *parameter = parserNode(parser, RangeNodeParameter);
        parameter->name = parserExpectName(parser);
        rangeNodeAppend(parser->arena, closure, parameter);
        if (parserAt(parser, ",")) parserAdvance(parser);
    }
    parserExpect(parser, "in");
    if (parser->failed) return closure;
    /* The body is its own statements, even inside a condition; a
     * condition's bindings do not reach into it. */
    int outerCondition = parser->conditionDepth, outerGeneric = parser->genericDepth, outerNegated = parser->negated;
    int outerLoop = parser->loopHead;
    parser->loopHead = 0;
    RangeNode *outerBindings = parser->bindings;
    parser->conditionDepth = 0;
    parser->genericDepth = 0;
    parser->bindings = NULL;
    parser->negated = 0;
    closure->a = parseClosureBody(parser);
    parserExpect(parser, "}");
    parser->conditionDepth = outerCondition;
    parser->loopHead = outerLoop;
    parser->genericDepth = outerGeneric;
    parser->bindings = outerBindings;
    parser->negated = outerNegated;
    return closure;
}

#ifndef RANGE_SEED
RangeNode *readListLiteral(RangeParser *parser);

long compilerAtGlyph(RangeParser *parser, unsigned char glyph)
{
    return parserAtKind(parser,RangeTokenSymbol) && parser->current.length == 1
        && (unsigned char)parser->current.text[0] == glyph;
}

long compilerTakeGlyph(RangeParser *parser, unsigned char glyph)
{
    if (!compilerAtGlyph(parser,glyph)) return 0;
    parserAdvance(parser);
    return 1;
}

RangeNode *compilerOpenList(RangeParser *parser, unsigned char glyph)
{
    if (!compilerAtGlyph(parser,glyph)) return NULL;
    RangeNode *list = parserNode(parser,RangeNodeList);
    parserAdvance(parser);
    return list;
}

long compilerAppendExpression(RangeParser *parser, RangeNode *list)
{
    RangeNode *value = parseExpression(parser,0);
    if (parser->failed) return 0;
    rangeNodeAppend(parser->arena,list,value);
    return 1;
}

void compilerListError(RangeParser *parser, const char *message, long showToken)
{
    RangeToken *token = &parser->current;
    if (showToken) parserFail(parser,token,"%s, found '%.*s'",message,(int)token->length,token->text);
    else parserFail(parser,token,"%s",message);
}
#endif

static RangeNode *parsePrimary(RangeParser *parser)
{
    if (parser->failed) return NULL;
    RangeToken token = parser->current;
    if (startsClosure(parser)) return parseClosure(parser);
    if (parserAt(parser, "{")) {
        RangeNode *value = parseValueBlock(parser);
        parser->lastValueBlock = value;
        return value;
    }

    if (token.kind == RangeTokenInteger) {
        RangeNode *node = parserNode(parser, RangeNodeInteger);
        node->name = rangeArenaIntern(parser->arena, token.text, token.length);
        if (!compilerInteger(node)) {
            parserFail(parser, &token, "numeric literal exceeds the C parser's signed 64-bit storage; Range literal materialization is not implemented");
        }
        parserAdvance(parser);
        return node;
    }
    if (token.kind == RangeTokenFloat) {
        RangeNode *node = parserNode(parser, RangeNodeFloat);
        node->name = rangeArenaIntern(parser->arena, token.text, token.length);
        parserAdvance(parser);
        return node;
    }
    if (token.kind == RangeTokenString) return parseString(parser);
    if (parserAt(parser, ".")) {
        if (!parser->tested && parserPeek(parser)->kind == RangeTokenName) {
            parserFail(parser, &parser->current, "a leading '.' needs a named slot or a case test; otherwise write the enum name");
            return parserNode(parser, RangeNodeCase);
        }
        parser->tested = 0;
        RangeNode *node = parserNode(parser, RangeNodeCase);
        parserAdvance(parser);
        node->name = parserExpectName(parser);
        return node;
    }
    if (parserAt(parser, "#")) {
        RangeNode *node = parserNode(parser, RangeNodeEnvironment);
        parserAdvance(parser);
        node->name = parserSpliceName(parser);
        if (parser->conditionDepth == 0 && parserAt(parser, "{")) {
            /* #graph quotes declarations and the lines of a construct; inside it,
             * #target.name or a macro local such as #width splices a
             * macro-time value and a bare name resolves where the code lands. */
            if (strcmp(node->name, "graph") != 0) {
                parserFail(parser, &parser->current, "only #graph opens emitted code");
                return node;
            }
            RangeNode *emission = parserNode(parser, RangeNodeEmission);
            emission->a = node;
            emission->b = parserNode(parser, RangeNodeBlock);
            emission->b->name = "graph";
            parserExpect(parser, "{");
            while (!parser->failed && !parserAt(parser, "}")
                   && !parserAtKind(parser, RangeTokenEnd)) {
                if (emission->b->itemCount) parseLineSeparator(parser, "declarations");
                if (parser->failed) break;
                if (parser->graphLead) {
                    /* `@builtin #graph { … }`: each line applies the macros
                     * written on the block, parsed again for it so that
                     * every line has applications of its own. */
                    RangeParser here = *parser;
                    *parser = *(const RangeParser *)here.graphLead;
                    RangeNode *lead = parseAttributes(parser);
                    *parser = here;
                    parser->leading = lead;
                }
                if (!parseDeclaration(parser, emission->b)) break;
            }
            parserExpect(parser, "}");
            return emission;
        }
        return node;
    }
    if (parserAt(parser, "@")) {
        const RangeToken *ahead = parserPeek(parser);
        if (rangeTokenIs(ahead, "many") || rangeTokenIs(ahead, "any")
            || rangeTokenIs(ahead, "one")) {
            RangeNode *node = parserNode(parser, RangeNodeManyLiteral);
            parserAdvance(parser);
            node->name = rangeArenaIntern(parser->arena, parser->current.text,
                                          parser->current.length);
            parserAdvance(parser);
            if (parserAt(parser, "(")) parseArgumentList(parser, node);
            return node;
        }
        RangeNode *node = parserNode(parser, RangeNodeAttribute);
        parserAdvance(parser);
        node->name = parserExpectName(parser);
        if (parserAt(parser, "(")) parseArgumentList(parser, node);
        return node;
    }
    if (parserAt(parser, "(")) {
        int outerGenericDepth = parser->genericDepth;
        int outerLoop = parser->loopHead;
        parser->loopHead = 0;
        parser->genericDepth = 0;
        parserAdvance(parser);
        RangeNode *inner = parseExpression(parser, 0);
        parserExpect(parser, ")");
        parser->genericDepth = outerGenericDepth;
        parser->loopHead = outerLoop;
        return inner;
    }
#ifdef RANGE_SEED
    // Only the bootstrap compiler needs to read lists before Range can.
    if (parserAt(parser, "[")) {
        int outerGenericDepth = parser->genericDepth;
        int outerLoop = parser->loopHead;
        parser->loopHead = 0;
        RangeNode *list = parserNode(parser, RangeNodeList);
        parser->genericDepth = 0;
        parserAdvance(parser);
        while (!parser->failed && !parserAt(parser, "]")) {
            rangeNodeAppend(parser->arena, list, parseExpression(parser, 0));
            parseSeparator(parser, "]", "values");
        }
        parserExpect(parser, "]");
        parser->genericDepth = outerGenericDepth;
        parser->loopHead = outerLoop;
        return list;
    }
#else
    if (token.kind == RangeTokenSymbol) {
        int depth = parser->genericDepth, loop = parser->loopHead;
        parser->genericDepth = parser->loopHead = 0;
        RangeNode *list = readListLiteral(parser);
        parser->genericDepth = depth;
        parser->loopHead = loop;
        if (list) return list;
    }
#endif
    if (token.kind == RangeTokenName) {
        RangeNode *node = parserNode(parser, RangeNodeName);
        node->name = parserExpectName(parser);
        node->integer = RangeNameRead;
        return node;
    }
    parserFail(parser, &token, "unexpected '%.*s' in expression",
               (int)token.length, token.text);
    return NULL;
}

/* A splice in a type position inside #graph: `#target.name` or a macro
 * local such as `#element`, read through `.field` steps only. */
static RangeNode *parseTypeSplice(RangeParser *parser)
{
    RangeNode *value = parsePrimary(parser);
    while (!parser->failed && parserAt(parser, ".")) {
        RangeNode *access = parserNode(parser, RangeNodeMemberAccess);
        parserAdvance(parser);
        access->a = value;
        access->name = parserExpectName(parser);
        value = access;
    }
    return value;
}

/* In a value position, a block of expressions supplies a collection
 * argument. Preserve its braces for --tree, and reuse ordinary list typing,
 * insertion and evaluation. A condition still owns its following block. */
static RangeNode *parseTrailingList(RangeParser *parser)
{
    RangeNode *list = parserNode(parser, RangeNodeList);
    list->flags |= RangeFlagImplicit;
    parserExpect(parser, "{");
    while (!parser->failed && !parserAt(parser, "}") && !parserAtKind(parser, RangeTokenEnd)) {
        if (list->itemCount) parseLineSeparator(parser, "values");
        if (parser->failed) break;
        rangeNodeAppend(parser->arena, list, parseExpression(parser, 0));
    }
    parserExpect(parser, "}");
    return list;
}

static RangeNode *parsePostfix(RangeParser *parser)
{
    RangeNode *value = parsePrimary(parser);
    while (!parser->failed) {
        if (value && startsGenericArguments(parser)) {
            if (value->generics) {
                parserFail(parser, &parser->current, "duplicate generic argument list");
                break;
            }
            value->generics = parseGenericArguments(parser, 1);
            continue;
        }
        if (value && value->kind == RangeNodeName && !(value->flags & RangeFlagOptional)
            && parserAt(parser, "?") && rangeTokenIs(parserPeek(parser), ".")) {
            /* `Int?.absent`: a case of the optional type, as in a type position. */
            parserAdvance(parser);
            value->flags |= RangeFlagOptional;
            continue;
        }
        if (parserAt(parser, ".")) {
            RangeNode *access = parserNode(parser, RangeNodeMemberAccess);
            parserAdvance(parser);
            access->a = value;
            access->name = parserExpectName(parser);
            if (parserAt(parser, "(")) {
                RangeNode *call = parserNode(parser, RangeNodeCall);
                call->a = access;
                parseArgumentList(parser, call);
                value = call;
            } else {
                value = access;
            }
            continue;
        }
        if (parserAt(parser, "(")) {
            RangeNode *call = parserNode(parser, RangeNodeCall);
            call->a = value;
            /* A case payload can itself contain cases. */
            parser->pattern = value && value->kind == RangeNodeCase;
            parseArgumentList(parser, call);
            value = call;
            continue;
        }
        if (value && !parser->conditionDepth && parserAt(parser, "{")) {
            int closure = startsClosure(parser);
            if (!closure && (parser->loopHead || newlineBefore(parser) || parser->genericDepth
                || (value->kind != RangeNodeName && value->kind != RangeNodeMemberAccess && value->kind != RangeNodeCall))) break;
            RangeNode *argument = parserNode(parser, RangeNodeArgument);
            argument->flags |= RangeFlagImplicit;
            argument->a = closure ? parseClosure(parser) : parseTrailingList(parser);
            if (value->kind != RangeNodeCall) {
                RangeNode *call = parserNode(parser, RangeNodeCall);
                call->a = value;
                value = call;
            }
            rangeNodeAppend(parser->arena, value, argument);
            continue;
        }
        break;
    }
    return value;
}

static RangeNode *parseUnary(RangeParser *parser)
{
    if (parserAt(parser, "$")) {
        /* `$amount`, `$cart.count`: a state passed to a binding input. */
        RangeNode *node = parserNode(parser, RangeNodeBindingArgument);
        parserAdvance(parser);
        if (parser->current.kind != RangeTokenName) {
            parserFail(parser, &parser->current, "'$' passes a state to a binding: write $ before its name, as in $amount");
            return node;
        }
        node->a = parsePostfix(parser);
        return node;
    }
    if (parserAt(parser, "!") || parserAt(parser, "-")) {
        RangeNode *node = parserNode(parser, RangeNodeUnary);
        node->name = rangeArenaIntern(parser->arena, parser->current.text,
                                      parser->current.length);
        int negation = parserAt(parser, "!");
        parserAdvance(parser);
        parser->negated += negation;
        node->a = parseUnary(parser);
        parser->negated -= negation;
        return node;
    }
    return parsePostfix(parser);
}

static RangeNode *parseExpression(RangeParser *parser, int level)
{
    if (level >= RANGE_PRECEDENCE_LEVELS) return parseUnary(parser);
    RangeNode *left = parseExpression(parser, level + 1);
    while (!parser->failed && parser->current.kind == RangeTokenSymbol) {
        if (parser->genericDepth > 0 && parserAt(parser, ">")) break;
        if (operatorLine(parser)) break;
        const char *matched = NULL;
        for (int index = 0; RANGE_PRECEDENCE[level][index] != NULL; ++index) {
            if (rangeTokenIs(&parser->current, RANGE_PRECEDENCE[level][index])) {
                matched = RANGE_PRECEDENCE[level][index];
                break;
            }
        }
        if (!matched) break;
        RangeNode *node = parserNode(parser, RangeNodeBinary);
        node->name = matched;
        node->a = left;
        parserAdvance(parser);
        // The right side of a case test gets its enum from the left.
        parser->tested = (!strcmp(matched, "=") || !strcmp(matched, "!=")) && parserAt(parser, ".");
        // `!=` negates what its right side tests, so that binds nothing.
        int negation = !strcmp(matched, "!=");
        parser->negated += negation;
        node->b = parseExpression(parser, level + 1);
        parser->negated -= negation;
        left = node;
        if (level == RANGE_INTERVAL_LEVEL) {
            if (parserAt(parser, "..<"))
                parserFail(parser, &parser->current, "'..<' does not chain; parenthesize one interval");
            break;
        }
    }
    return left;
}

/* ---- statements ------------------------------------------------------ */

/* A comparison computes a Bool and changes nothing, so it is not a
 * statement: its result would be unused. */
static void rejectComparisonStatement(RangeParser *parser, const RangeNode *expression)
{
    static const char *const comparisons[] = {"=", "!=", "<", ">", "<=", ">=", NULL};
    if (parser->failed || !expression || expression->kind != RangeNodeBinary) return;
    for (size_t i = 0; comparisons[i]; ++i) {
        if (strcmp(expression->name, comparisons[i]) != 0) continue;
        parserFailAt(parser, expression, "the result of this comparison is unused; related: assigning a value is written name: value");
        return;
    }
}

/* A value that only reads: a literal, a name, a member, or operators over
 * them or a list of them. Written as a statement it does nothing, since a value is a block's
 * outcome only after `->` or where the block is given as a value. */
static int plainValue(const RangeNode *expression)
{
    if (!expression) return 0;
    switch (expression->kind) {
    case RangeNodeInteger: case RangeNodeFloat: case RangeNodeString: case RangeNodeName: return 1;
    case RangeNodeMemberAccess: case RangeNodeUnary: return plainValue(expression->a);
    case RangeNodeBinary: return plainValue(expression->a) && plainValue(expression->b);
    case RangeNodeList:
        for (size_t i = 0; i < expression->itemCount; ++i) if (!plainValue(expression->items[i])) return 0;
        return 1;
    default: return 0;
    }
}

/* An expression that acts: a call, other than one that builds a case such
 * as `.present(n)` or `Int?.present(n)`, and #graph. After `->` any other
 * expression is a value. */
static int actionExpression(const RangeNode *expression)
{
    if (!expression) return 1;
    if (expression->kind == RangeNodeEmission) return 1;
    const RangeNode *callee = expression->kind == RangeNodeCall ? expression->a : NULL;
    if (callee && callee->kind == RangeNodeMemberAccess && callee->a && callee->a->kind == RangeNodeName
        && (callee->a->flags & RangeFlagOptional)) return 0;
    return expression->kind == RangeNodeCall && !(callee && callee->kind == RangeNodeCase);
}

/* What follows a branch's `->`, its entry's body. In a block of statements:
 * a block (`{}` does nothing), or one statement: return, break, continue,
 * an assignment, or an expression. A call is an action, and the block
 * carries on after it; any other expression is a value, the outcome, which
 * leaves the construct with it as `return` does: `n > 10 -> "big"`. In a block given as a value (`value`): an expression, which the
 * branch yields (its a) unless it is a call that diverges, or a block, or
 * one return, break, or continue, which must leave; `{}` and assignments
 * yield nothing. */
static void parseArm(RangeParser *parser, RangeNode *entry, int value)
{
    RangeNode *body = parserNode(parser, RangeNodeBlock);
    entry->b = body;
    if (parserAt(parser, "{")) {
        RangeToken open = parser->current;
        entry->b = parseBlock(parser);
        if (value && !parser->failed && !entry->b->itemCount)
            parserFail(parser, &open, "'{}' does nothing, so it is not a branch of a block given as a value; "
                       "yield a value, or leave with return, break, continue, or a call that never returns");
        return;
    }
    static const char *const blocks[] = {"let", "state", "derived", "binding", "for", NULL};
    for (size_t i = 0; blocks[i]; ++i)
        if (parserAt(parser, blocks[i])) {
            parserFail(parser, &parser->current, "'%s' is not a branch's action by itself; write the action as a block, { %s … }",
                       blocks[i], blocks[i]);
            return;
        }
    if (parserAt(parser, "return") || parserAt(parser, "break") || parserAt(parser, "continue")) {
        RangeNode *statement = parseStatement(parser);
        if (statement) rangeNodeAppend(parser->arena, body, statement);
        return;
    }
    RangeNode *expression = parseExpression(parser, 0);
    if (parserAt(parser, "->") && !newlineBefore(parser)) {
        parserFail(parser, &parser->current, "a branch's action is one statement or a block; conditions are joined with '&', "
                   "as in a & b -> action");
        return;
    }
    if (parserAt(parser, ":")) {
        if (value) {
            parserFail(parser, &parser->current, "an assignment yields no value; a branch of a block given as a value yields its value or diverges");
            return;
        }
        RangeNode *assign = parserNode(parser, RangeNodeAssign);
        parserAdvance(parser);
        assign->a = expression;
        assign->b = parseExpression(parser, 0);
        rangeNodeAppend(parser->arena, body, assign);
        return;
    }
    if (value) { entry->a = expression; return; }
    if (!parser->failed && !actionExpression(expression)) {
        RangeNode *leave = rangeNodeCreate(parser->arena, RangeNodeReturn, expression->path, expression->line, expression->column);
        leave->a = expression;
        rangeNodeAppend(parser->arena, body, leave);
        return;
    }
    RangeNode *statement = parserNode(parser, RangeNodeExpressionStatement);
    statement->a = expression;
    /* Typing warns of a call that does nothing and that nothing uses (3). */
    statement->integer = !parser->macroDepth && expression && expression->kind == RangeNodeCall ? 3 : 0;
    rangeNodeAppend(parser->arena, body, statement);
}

/* ---- conditions ------------------------------------------------------
 * A branch's condition may bind names through case
 * tests, `phase = .failed(let reason)`. A name is bound only where the result
 * reaches the branch: in a case test that `&` and `|` join into the condition,
 * not inside another expression's operand. It is visible to the right of
 * its test, through `&`, and in the body; to its left the same name is
 * what it names outside. Both sides of `|` bind the same names, the right
 * side's bindings standing for the left's. */

typedef struct { RangeNode **lets; size_t count, capacity; } Bound;

static RangeNode *boundNamed(const Bound *bound, const char *name)
{
    for (size_t i = 0; i < bound->count; ++i) if (!strcmp(bound->lets[i]->name, name)) return bound->lets[i];
    return NULL;
}

static void boundAdd(Bound *bound, RangeNode *let)
{
    if (bound->count == bound->capacity) {
        bound->capacity = bound->capacity ? bound->capacity * 2 : 8;
        bound->lets = realloc(bound->lets, bound->capacity * sizeof(*bound->lets));
    }
    bound->lets[bound->count++] = let;
}

static int bindingsName(const RangeNode *bindings, const char *name)
{
    for (size_t i = 0; bindings && i < bindings->itemCount; ++i) if (!strcmp(bindings->items[i]->name, name)) return 1;
    return 0;
}

static void bindingsRemove(RangeNode *bindings, const RangeNode *let)
{
    for (size_t i = 0; i < bindings->itemCount; ++i)
        if (bindings->items[i] == let) {
            memmove(bindings->items + i, bindings->items + i + 1, (bindings->itemCount - i - 1) * sizeof(*bindings->items));
            --bindings->itemCount;
            return;
        }
}

/* `joined`: the node's value is joined into the condition by `&` and `|`
 * only. `visible` holds the names bound to its left; `made` collects what it
 * binds. */
static void scanCondition(RangeParser *parser, RangeNode *node, int joined, Bound *visible, Bound *made, RangeNode *bindings)
{
    if (!node || parser->failed) return;
    switch (node->kind) {
    case RangeNodeBinary:
        if (!strcmp(node->name, "&")) {
            scanCondition(parser, node->a, joined, visible, made, bindings);
            scanCondition(parser, node->b, joined, visible, made, bindings);
            return;
        }
        if (!strcmp(node->name, "=")) {
            // What a case form on the right binds, the test binds.
            scanCondition(parser, node->a, 0, visible, made, bindings);
            scanCondition(parser, node->b, joined, visible, made, bindings);
            return;
        }
        if (!strcmp(node->name, "|")) {
            Bound left = {0}, right = {0};
            size_t mark = visible->count;
            scanCondition(parser, node->a, joined, visible, &left, bindings);
            visible->count = mark;
            scanCondition(parser, node->b, joined, visible, &right, bindings);
            visible->count = mark;
            for (size_t i = 0; i < right.count && !parser->failed; ++i) {
                RangeNode *first = boundNamed(&left, right.lets[i]->name);
                if (!first) {
                    parserFailAt(parser, right.lets[i], "'%s' is bound on one side of '|' only; both sides bind the same names",
                                 right.lets[i]->name);
                    break;
                }
                right.lets[i]->resolvedDeclaration = first;
                bindingsRemove(bindings, right.lets[i]);
            }
            for (size_t i = 0; i < left.count && !parser->failed; ++i)
                if (!boundNamed(&right, left.lets[i]->name))
                    parserFailAt(parser, left.lets[i], "'%s' is bound on one side of '|' only; both sides bind the same names",
                                 left.lets[i]->name);
            for (size_t i = 0; i < left.count; ++i) { boundAdd(made, left.lets[i]); boundAdd(visible, left.lets[i]); }
            free(left.lets);
            free(right.lets);
            return;
        }
        break;
    case RangeNodePattern:
        if (node->integer != RangePatternBind) return;
        if (!joined) {
            parserFailAt(parser, node->a, "'let %s' binds a name only in a case test that '&' or '|' joins into the condition",
                         node->a->name);
            return;
        }
        if (boundNamed(visible, node->a->name) || boundNamed(made, node->a->name)) {
            parserFailAt(parser, node->a, "'%s' is bound twice in this condition", node->a->name);
            return;
        }
        boundAdd(made, node->a);
        return;
    case RangeNodeCall: {
        // A case test's arguments are patterns; what they bind is visible
        // after the test, not to the other arguments.
        scanCondition(parser, node->a, 0, visible, made, bindings);
        Bound own = {0};
        for (size_t i = 0; i < node->itemCount && !parser->failed; ++i) {
            RangeNode *value = node->items[i]->a;
            int pattern = value && (value->kind == RangeNodePattern
                || (value->kind == RangeNodeCall && value->a && (value->a->kind == RangeNodeCase
                    || (value->a->kind == RangeNodeMemberAccess && node->a && node->a->kind != RangeNodeName))));
            size_t mark = visible->count;
            for (size_t k = 0; k < own.count; ++k) boundAdd(visible, own.lets[k]);
            Bound inner = {0};
            scanCondition(parser, value, pattern && joined, visible, &inner, bindings);
            visible->count = mark;
            for (size_t k = 0; k < inner.count; ++k) boundAdd(&own, inner.lets[k]);
            free(inner.lets);
        }
        for (size_t k = 0; k < own.count; ++k) { boundAdd(made, own.lets[k]); boundAdd(visible, own.lets[k]); }
        free(own.lets);
        return;
    }
    case RangeNodeName:
        // Left of the test that binds it, a name is what it names outside:
        // in `limit > 0 & bound = .present(let limit)` the first limit is the outer one.
        if (bindingsName(bindings, node->name) && !boundNamed(visible, node->name)) node->flags |= RangeFlagEarlier;
        return;
    case RangeNodeClosure: case RangeNodeSwitch:
        return; /* their own names */
    default: break;
    }
    scanCondition(parser, node->a, 0, visible, made, bindings);
    scanCondition(parser, node->b, 0, visible, made, bindings);
    scanCondition(parser, node->c, 0, visible, made, bindings);
    for (size_t i = 0; i < node->itemCount; ++i) scanCondition(parser, node->items[i], 0, visible, made, bindings);
}

/* A condition whose case tests may bind names into `bindings`, the arm's
 * or the filter's. */
static RangeNode *parseCondition(RangeParser *parser, int level, RangeNode *bindings)
{
    RangeNode *outer = parser->bindings;
    int negated = parser->negated;
    parser->bindings = bindings;
    parser->negated = 0;
    RangeNode *condition = parseExpression(parser, level);
    parser->bindings = outer;
    parser->negated = negated;
    return condition;
}

/* Checks where a condition binds; the first `earlier` bindings, a for
 * pattern's, are bound before it. */
static void checkCondition(RangeParser *parser, RangeNode *condition, RangeNode *bindings, size_t earlier)
{
    Bound visible = {0}, made = {0};
    for (size_t i = 0; i < earlier && i < bindings->itemCount; ++i) boundAdd(&visible, bindings->items[i]);
    scanCondition(parser, condition, 1, &visible, &made, bindings);
    free(visible.lets);
    free(made.lets);
}

/* `fruit = Apple -> colors: colors + 1`: a branch, a statement whose action
 * runs when its condition holds; every branch of a block whose condition
 * holds runs, in order. Inside the action, the condition's case tests
 * narrow and its `let`s are bound. It is a switch node with one arm, and a
 * default the compiler writes that does nothing, as the `for` filter lowers
 * to. */
static RangeNode *parseBranch(RangeParser *parser, RangeNode *condition, RangeNode *bindings)
{
    RangeNode *node = rangeNodeCreate(parser->arena, RangeNodeSwitch, condition->path, condition->line, condition->column);
    node->c = parserNode(parser, RangeNodeBlock);
    node->c->name = "subjects";
    RangeNode *entry = rangeNodeCreate(parser->arena, RangeNodeSwitchCase, condition->path, condition->line, condition->column);
    RangeNode *row = rangeNodeCreate(parser->arena, RangeNodePattern, condition->path, condition->line, condition->column);
    row->integer = RangePatternRow;
    row->c = bindings;
    row->b = condition;
    checkCondition(parser, row->b, row->c, 0);
    entry->c = row->c;
    rangeNodeAppend(parser->arena, entry, row);
    parserExpect(parser, "->");
    parseArm(parser, entry, 0);
    rangeNodeAppend(parser->arena, node, entry);
    RangeNode *rest = parserNode(parser, RangeNodeSwitchCase);
    rest->flags |= RangeFlagLiteral | RangeFlagImplicit;
    rest->b = parserNode(parser, RangeNodeBlock);
    rangeNodeAppend(parser->arena, node, rest);
    return node;
}

/* `-> action`: a branch with no condition, which reads as "otherwise". Its
 * action is the statement itself, and a value is the outcome, as after a
 * condition: `-> "small"` is `return "small"`, `-> return x` is
 * `return x`. A call is an action, except as the last line of a construct's
 * body, where it is the outcome (see outcomeAtEnd): its statement's integer
 * is 2. `-> { … }` runs its statements, a switch node of only a default. */
static RangeNode *parseConditionless(RangeParser *parser)
{
    RangeNode *entry = parserNode(parser, RangeNodeSwitchCase);
    entry->flags |= RangeFlagLiteral; /* the default arm: it always runs */
    parserExpect(parser, "->");
    int braced = parserAt(parser, "{");
    parseArm(parser, entry, 0);
    if (parser->failed) return NULL;
    if (!braced) {
        RangeNode *statement = entry->b->itemCount ? entry->b->items[0] : NULL;
        if (statement && statement->kind == RangeNodeExpressionStatement) statement->integer = 2;
        return statement;
    }
    RangeNode *node = rangeNodeCreate(parser->arena, RangeNodeSwitch, entry->path, entry->line, entry->column);
    node->c = rangeNodeCreate(parser->arena, RangeNodeBlock, entry->path, entry->line, entry->column);
    node->c->name = "subjects";
    rangeNodeAppend(parser->arena, node, entry);
    return node;
}

/* A construct's body whose last line is `-> call()` gives the call's value:
 * there the conditionless branch is the outcome. */
static void outcomeAtEnd(RangeParser *parser, RangeNode *body)
{
    if (!body || !body->itemCount) return;
    RangeNode *last = body->items[body->itemCount - 1];
    if (last->kind != RangeNodeExpressionStatement || last->integer != 2) return;
    RangeNode *leave = rangeNodeCreate(parser->arena, RangeNodeReturn, last->path, last->line, last->column);
    leave->a = last->a;
    body->items[body->itemCount - 1] = leave;
}

/* `{ n = 0 -> "zero";  n < 0 -> "negative";  "positive" }`: a block where a
 * value is expected. Its lines are branches, `condition -> value`, tried in
 * order, and it is the value of the first whose condition holds; its last
 * line has no condition, so it yields on every path: a value, written bare
 * or as `-> "positive"`, or `-> return x`, which leaves. A branch may also
 * leave, with return, break or continue. It is the switch node those
 * branches and that last line, its default, make; a block with no branch is
 * its one value. Other statements inside it are not implemented. */
static RangeNode *parseValueBlock(RangeParser *parser)
{
    RangeNode *node = parserNode(parser, RangeNodeSwitch);
    node->flags |= RangeFlagValue;
    node->c = parserNode(parser, RangeNodeBlock);
    node->c->name = "subjects";
    RangeToken open = parser->current;
    int outerCondition = parser->conditionDepth, outerGeneric = parser->genericDepth, outerNegated = parser->negated;
    int outerLoop = parser->loopHead;
    parser->loopHead = 0;
    RangeNode *outerBindings = parser->bindings;
    parser->conditionDepth = 0;
    parser->genericDepth = 0;
    parser->bindings = NULL;
    parser->negated = 0;
    parserExpect(parser, "{");
    RangeNode *rest = NULL; /* the last line, the default arm */
    size_t lines = 0;
    while (!parser->failed && !parserAt(parser, "}") && !parserAtKind(parser, RangeTokenEnd)) {
        if (lines++) parseLineSeparator(parser, "branches");
        if (parser->failed || parserAt(parser, "}")) break;
        if (rest) {
            parserFail(parser, &parser->current, "a line with no condition ends its block; nothing follows it");
            break;
        }
        static const char *const statements[] = {"let", "state", "derived", "binding", "for", NULL};
        for (size_t i = 0; statements[i] && !parser->failed; ++i)
            if (parserAt(parser, statements[i]))
                parserFail(parser, &parser->current, "'%s' in a block given as a value is not implemented: its lines are "
                           "branches, as in n = 0 -> \"zero\", and a last value", statements[i]);
        if (parser->failed) break;
        RangeNode *entry = parserNode(parser, RangeNodeSwitchCase);
        RangeNode *condition = NULL;
        if (parserAt(parser, "->")) {
            entry->flags |= RangeFlagLiteral; /* the default arm */
            rest = entry;
        } else {
            RangeNode *bindings = parserNode(parser, RangeNodeBlock);
            bindings->name = "bindings";
            condition = parseCondition(parser, 0, bindings);
            if (parser->failed || !condition) break;
            if (!parserAt(parser, "->") || newlineBefore(parser)) {
                if (bindings->itemCount)
                    parserFailAt(parser, bindings->items[0], "'let %s' binds a name only in the condition of a branch",
                                 bindings->items[0]->name);
                else if (parserAt(parser, ":"))
                    parserFail(parser, &parser->current, "an assignment in a block given as a value is not implemented: "
                               "its lines are branches and a last value");
                entry->flags |= RangeFlagLiteral;
                entry->b = rangeNodeCreate(parser->arena, RangeNodeBlock, condition->path, condition->line, condition->column);
                entry->a = condition;
                rest = entry;
                continue;
            }
            RangeNode *row = rangeNodeCreate(parser->arena, RangeNodePattern, condition->path, condition->line, condition->column);
            row->integer = RangePatternRow;
            row->c = bindings;
            row->b = condition;
            checkCondition(parser, row->b, row->c, 0);
            entry->c = row->c;
            rangeNodeAppend(parser->arena, entry, row);
        }
        parserAdvance(parser);
        /* `-> { … }` is a nested value, or a block that leaves. */
        RangeParser probe = *parser;
        RangeNode *inner = NULL;
        if (parserAt(parser, "{") && !startsClosure(parser)) {
            const RangeToken *first = parserPeek(parser);
            if (!rangeTokenIs(first, "return") && !rangeTokenIs(first, "break") && !rangeTokenIs(first, "continue"))
                inner = parseValueBlock(&probe);
        }
        if (inner && !probe.failed) {
            *parser = probe;
            entry->b = parserNode(parser, RangeNodeBlock);
            entry->a = inner;
        } else parseArm(parser, entry, 1);
        if (!condition) continue;
        rangeNodeAppend(parser->arena, node, entry);
    }
    if (!parser->failed && !rest)
        parserFail(parser, &open, node->itemCount
                   ? "a block given as a value yields on every path; its last line has no condition"
                   : "'{}' yields no value");
    parserExpect(parser, "}");
    parser->conditionDepth = outerCondition;
    parser->loopHead = outerLoop;
    parser->genericDepth = outerGeneric;
    parser->bindings = outerBindings;
    parser->negated = outerNegated;
    if (parser->failed) return rest ? rest->a : NULL;
    if (!node->itemCount && rest->a) return rest->a;
    rangeNodeAppend(parser->arena, node, rest);
    return node;
}

static RangeNode *forNode(RangeParser *parser, RangeNode *at, RangeNodeKind kind, const char *name)
{
    RangeNode *node = rangeNodeCreate(parser->arena, kind, at->path, at->line, at->column);
    node->name = name ? rangeArenaIntern(parser->arena, name, strlen(name)) : NULL;
    return node;
}

static RangeNode *forArgument(RangeParser *parser, RangeNode *at, const char *label, RangeNode *value)
{
    RangeNode *argument = forNode(parser, at, RangeNodeArgument, label);
    argument->a = value;
    return argument;
}

static RangeNode *forInteger(RangeParser *parser, RangeNode *at, long long value)
{
    RangeNode *literal = forNode(parser, at, RangeNodeInteger, value ? "1" : "0");
    literal->integer = value;
    return literal;
}

/* The one switch node `for` lowers to: over `subject`, an arm for `pattern`
 * and `condition` that runs `body`, and a default the compiler writes that
 * runs `otherwise`. */
static RangeNode *forSwitch(RangeParser *parser, RangeNode *at, RangeNode *subject, RangeNode *pattern,
                            RangeNode *condition, RangeNode *body, RangeNode *otherwise)
{
    RangeNode *node = forNode(parser, at, RangeNodeSwitch, NULL);
    node->a = subject;
    RangeNode *entry = forNode(parser, at, RangeNodeSwitchCase, NULL);
    pattern->b = condition;
    entry->c = pattern->c;
    rangeNodeAppend(parser->arena, entry, pattern);
    entry->b = body;
    rangeNodeAppend(parser->arena, node, entry);
    RangeNode *rest = forNode(parser, at, RangeNodeSwitchCase, NULL);
    rest->flags |= RangeFlagLiteral | RangeFlagImplicit;
    rest->b = otherwise;
    rangeNodeAppend(parser->arena, node, rest);
    return node;
}

/* `for element in sequence & condition { body }` calls the function the
 * sequence's type declares with @iteration, at positions 0, 1, 2, … until it
 * returns absence. The element is a name or `_`. The condition filters the
 * elements, and its case tests bind names for the body:
 * `for s in shapes & s = .group(let items) & items.count > 3 { … }`. It never
 * ends the loop.
 * The loop is written in ordinary nodes; the names it adds contain a space,
 * so source cannot name them:
 *
 *   let <for sequence>: sequence     (a copy: changing the sequence in the
 *   state <for index>: 0              body does not change the iteration)
 *   while {                          (a while without a condition)
 *       a switch node over <for sequence>.<@iteration>(<position>: <for index>):
 *           <present>(let element):
 *               <for index>: <for index> + 1
 *               body
 *           otherwise:
 *               break
 *   }
 *
 * <present> is the payload case of the optional the function returns. The parser knows no member
 * or case names: the call's member and label and the case's name are left
 * empty, and the type checker finds the @iteration function of the
 * sequence's type once that type is known, which takes the position as its
 * one argument, and the payload case of the optional it returns. The element
 * binding is a let, so a loop variable cannot be assigned; the position
 * advances before the body, so `continue` advances it too. */
static RangeNode *lowerFor(RangeParser *parser, RangeNode *node, const char *element,
                           RangeNode *sequence, RangeNode *body);

static RangeNode *parseFor(RangeParser *parser)
{
    RangeNode *node = parserNode(parser, RangeNodeFor);
    parserExpect(parser, "for");
    const char *element = "for element";
    if (parserAt(parser, "_")) {
        parserAdvance(parser);
    } else element = parserExpectName(parser);
    parserExpect(parser, "in");
    parser->conditionDepth += 1;
    /* The sequence is all that follows `in`: a condition on the element is a
     * branch in the body. */
    RangeNode *sequence = parseExpression(parser, RANGE_COMPARISON_LEVEL);
    if (!parser->failed && (parserAt(parser, "&") || parserAt(parser, "|")))
        parserFail(parser, &parser->current, "'for … in' names a sequence; a condition on the element is a branch in the body, "
                   "as in for x in xs { x > 0 -> … }");
    parser->conditionDepth -= 1;
    RangeNode *body = parseBlock(parser);
    if (parser->failed) return node;
    return lowerFor(parser, node, element, sequence, body);
}

static RangeNode *lowerFor(RangeParser *parser, RangeNode *node, const char *element,
                           RangeNode *sequence, RangeNode *body)
{
    RangeNode *loop = forNode(parser, node, RangeNodeBlock, NULL);
    RangeNode *copy = forNode(parser, node, RangeNodeLet, "for sequence");
    rangeNodeAppend(parser->arena, copy, forArgument(parser, node, NULL, sequence));
    RangeNode *index = forNode(parser, node, RangeNodeState, "for index");
    rangeNodeAppend(parser->arena, index, forArgument(parser, node, NULL, forInteger(parser, node, 0)));
    rangeNodeAppend(parser->arena, loop, copy);
    rangeNodeAppend(parser->arena, loop, index);

    RangeNode *repeat = forNode(parser, node, RangeNodeWhile, NULL);
    repeat->b = forNode(parser, node, RangeNodeBlock, NULL);

    /* The type checker finds the member by its @iteration role. */
    RangeNode *next = forNode(parser, node, RangeNodeCall, NULL);
    next->a = forNode(parser, node, RangeNodeMemberAccess, NULL);
    next->a->a = forNode(parser, node, RangeNodeName, "for sequence");
    rangeNodeAppend(parser->arena, next, forArgument(parser, node, NULL, forNode(parser, node, RangeNodeName, "for index")));

    /* <present>(let element): a case pattern without a name, which the type
     * checker resolves to the payload case of the optional the function returns. */
    RangeNode *bound = forNode(parser, node, RangeNodePattern, NULL);
    bound->integer = RangePatternCase;
    bound->flags |= RangeFlagApplication;
    bound->c = forNode(parser, node, RangeNodeBlock, "bindings");
    RangeNode *value = forNode(parser, node, RangeNodeLet, NULL);
    value->name = element;
    value->flags |= RangeFlagImplicit; /* the loop names it; no pattern writes `let` */
    rangeNodeAppend(parser->arena, bound->c, value);
    RangeNode *binding = forNode(parser, node, RangeNodePattern, NULL);
    binding->integer = RangePatternBind;
    binding->a = value;
    rangeNodeAppend(parser->arena, bound, forArgument(parser, node, NULL, binding));
    RangeNode *found = forNode(parser, node, RangeNodeBlock, NULL);
    RangeNode *end = forNode(parser, node, RangeNodeBlock, NULL);
    rangeNodeAppend(parser->arena, end, forNode(parser, node, RangeNodeBreak, NULL));
    rangeNodeAppend(parser->arena, repeat->b, forSwitch(parser, node, next, bound, NULL, found, end));

    RangeNode *step = forNode(parser, node, RangeNodeAssign, NULL);
    step->a = forNode(parser, node, RangeNodeName, "for index");
    step->b = forNode(parser, node, RangeNodeBinary, "+");
    step->b->a = forNode(parser, node, RangeNodeName, "for index");
    step->b->b = forInteger(parser, node, 1);
    rangeNodeAppend(parser->arena, found, step);

    RangeNode *run = body;
    rangeNodeAppend(parser->arena, found, run);
    rangeNodeAppend(parser->arena, loop, repeat);
    node->a = loop;
    return node;
}

/* Where a line ends: before a `}` or `;`, at the end of the source, or
 * where the next token starts on a later line. */
static int atLineEnd(RangeParser *parser)
{
    if (parserAt(parser, "}") || parserAt(parser, ";") || parserAtKind(parser, RangeTokenEnd)) return 1;
    for (size_t at = parser->previousEnd; at < parser->current.offset; ++at)
        if (parser->source[at] == '\n') return 1;
    return 0;
}

/* A function has no parameter list: a top line of its body with a type and
 * no value is an open slot, which a call fills, as a construction fills a
 * construct's. `let text: String` takes a value and `binding count: Int` a
 * binding. The slot becomes the function's parameter; parseFunction moves
 * it out of the body. The type is read here: a closure's type, a #splice in
 * a macro's #graph, or a type name. */
static RangeNode *parseSlot(RangeParser *parser, const RangeToken *name, int binding)
{
    RangeNode *parameter = rangeNodeCreate(parser->arena, RangeNodeParameter, parser->path, name->line, name->column);
    parameter->name = rangeArenaIntern(parser->arena, name->text, name->length);
    if (binding) parameter->flags |= RangeFlagBinding;
    parameter->rhsStart = parser->current.offset;
    if (parser->macroDepth && parserAt(parser, "#")) {
        parameter->b = parseTypeSplice(parser);
        parameter->rhsEnd = parser->previousEnd;
        return parameter;
    }
    int typeFlags = 0;
    RangeNode *typeGenerics = NULL;
    parser->functionTypes = 1; /* a slot may take a closure */
    const char *typeName = parseTypeName(parser, &typeFlags, &typeGenerics);
    parser->functionTypes = 0;
    parameter->flags |= typeFlags;
    parameter->b = rangeNodeCreate(parser->arena, RangeNodeName, parser->path, name->line, name->column);
    parameter->b->name = typeName;
    parameter->b->generics = typeGenerics;
    parameter->b->flags = typeFlags & RangeFlagFunction;
    parameter->rhsEnd = parser->previousEnd;
    return parameter;
}

/* Whether the top lines read so far declare `name`: a local or a slot. */
static int slotBodyDeclares(const RangeParser *parser, const char *name)
{
    const RangeNode *body = parser->slotBody;
    for (size_t i = 0; body && name && i < body->itemCount; ++i)
        if (body->items[i]->name && (rangeNodeDeclaresValue(body->items[i]->kind) || body->items[i]->kind == RangeNodeParameter)
            && strcmp(body->items[i]->name, name) == 0) return 1;
    return 0;
}

/* Whether `let name:` at a function's top is followed by what only a slot
 * is: a closure's type, or a #splice of a type alone on its line. A type
 * name is decided once it is read, in parseStatement. */
static int slotTypeAhead(RangeParser *parser)
{
    RangeParser probe = *parser;
    if (parserAt(&probe, "(")) {
        int depth = 0;
        do {
            if (parserAt(&probe, "(")) ++depth;
            else if (parserAt(&probe, ")")) --depth;
            parserAdvance(&probe);
        } while (depth > 0 && !probe.failed && probe.current.kind != RangeTokenEnd);
        return !probe.failed && parserAt(&probe, "->");
    }
    if (parser->macroDepth && parserAt(&probe, "#")) {
        (void)parseTypeSplice(&probe);
        return !probe.failed && atLineEnd(&probe);
    }
    return 0;
}

static RangeNode *parseStatement(RangeParser *parser)
{
    if (parser->failed) return NULL;
    int closure = parser->closureStatement;
    parser->closureStatement = 0;
    int slot = parser->slotLines;
    parser->slotLines = 0;
    if (parserAt(parser, "import")) {
        parserFail(parser, &parser->current, "'import' is written at a file's top level or in a construct, not in a block that runs");
        return NULL;
    }
    if (parserAt(parser, "@") && parser->macroDepth) {
        /* `@builtin #graph { … }`: macros written on a #graph block stand on
         * each of its lines. */
        RangeParser probe = *parser;
        (void)parseAttributes(&probe);
        if (!probe.failed && parserAt(&probe, "#") && rangeTokenIs(parserPeek(&probe), "graph")) {
            RangeParser *start = rangeArenaAllocate(parser->arena, sizeof(*start));
            *start = *parser;
            (void)parseAttributes(parser);
            const void *outer = parser->graphLead;
            parser->graphLead = start;
            RangeNode *statement = parseStatement(parser);
            parser->graphLead = outer;
            // The macros stand on the block's lines: with no line they stand on nothing.
            RangeNode *emission = statement && statement->kind == RangeNodeExpressionStatement ? statement->a : statement;
            if (!parser->failed && emission && emission->kind == RangeNodeEmission && emission->b && !emission->b->itemCount)
                parserFail(parser, &start->current, "macros written on #graph { } apply to each of its lines, and this one has none");
            return statement;
        }
    }
    if (parserAt(parser, "@")) {
        RangeNode *attributes = parseAttributes(parser);
        if (parserAt(parser, "{")) {
            RangeNode *emitted = parserNode(parser, RangeNodeMain);
            emitted->a = parseBlock(parser);
            outcomeAtEnd(parser, emitted->a);
            emitted->c = attributes;
            return emitted;
        }
        RangeNodeKind declared;
        if (parserAt(parser, "}") || parserAtKind(parser, RangeTokenEnd)
            || !(valueDeclarationKind(parser, &declared) || declares(parser, 0))) {
            /* An attribute applies to the declaration written after it. */
            RangeNode *first = attributes->itemCount ? attributes->items[0] : NULL;
            if (first) parserFailAt(parser, first, "'@%s' applies to the declaration written after it, and none follows",
                                    first->name ? first->name : "");
            else parserFail(parser, &parser->current, "an attribute applies to the declaration written after it, and none follows");
            return NULL;
        }
        parser->slotLines = slot;
        RangeNode *statement = parseStatement(parser);
        /* `@marked let value: Int`: macros applied to a slot, as to any declaration. */
        if (statement && statement->kind == RangeNodeParameter) statement->c = attributes;
        else if (statement) {
            statement->annotations = attributes;
            if (rangeNodeDeclaresValue(statement->kind) && attributesContain(attributes, "many")) {
                statement->flags |= RangeFlagMany;
            }
        }
        return statement;
    }
    if (parserAt(parser, "binding")) {
        if (!slot) {
            parserFail(parser, &parser->current, "a binding is a construct member or an open slot at the top of a function, given a state with $; "
                       "a block inside declares none");
            return NULL;
        }
        parserAdvance(parser);
        RangeToken name = parser->current;
        (void)parserExpectName(parser);
        parserExpect(parser, ":");
        if (parser->failed) return NULL;
        return parseSlot(parser, &name, 1);
    }
    if (parserAt(parser, "let") || parserAt(parser, "state") || parserAt(parser, "derived")) {
        RangeNode *node = parserNode(parser, parserAt(parser, "state") ? RangeNodeState
                                             : parserAt(parser, "derived") ? RangeNodeDerived : RangeNodeLet);
        parserAdvance(parser);
        RangeToken nameToken = parser->current;
        node->name = parserExpectName(parser);
        if (!parserAt(parser, ":") && node->kind == RangeNodeLet) return node;
        parserExpect(parser, ":");
        node->rhsStart = parser->current.offset;
        RangeToken rhsToken = parser->current;
        /* A macro's own lines hold its locals, which read the target and
         * other values (`let chosen: #target.members`, `let size: count`):
         * its slot is a let typed by a type's name, capitalised, or by a
         * macro type (`let pattern: String`, `let of: @nominal`). */
        int macroLine = slot && parser->slotBody && parser->slotBody == parser->macroTop;
        if (macroLine) {
            const char *type = parser->current.text;
            if (!parserAt(parser, "@") && !(parser->current.kind == RangeTokenName && type[0] >= 'A' && type[0] <= 'Z')) slot = 0;
        }
        if (slot && !macroLine && node->kind == RangeNodeLet && !parser->failed && slotTypeAhead(parser)) return parseSlot(parser, &nameToken, 0);
        if (rejectStoredFunctionType(parser)) return node;
        if (atTypePosition(parser)) {
            int typeFlags = 0;
            parser->functionTypes = slot && node->kind == RangeNodeLet; /* a slot may take a closure */
            node->typeName = parseTypeName(parser, &typeFlags, &node->generics);
            parser->functionTypes = 0;
            node->flags |= typeFlags;
            if (parserAt(parser, "(")) {
                node->flags |= RangeFlagApplication;
                parseArgumentList(parser, node);
            }
        } else {
            node->typeName = NULL;
            RangeNode *argument = parserNode(parser, RangeNodeArgument);
            argument->a = parseExpression(parser, 0);
            rangeNodeAppend(parser->arena, node, argument);
        }
        node->rhsEnd = parser->previousEnd;
        if (node->typeName && node->flags == 0 && node->itemCount == 0) {
            node->rhsReference = rangeNodeCreate(parser->arena, RangeNodeName,
                parser->path, rhsToken.line, rhsToken.column);
            node->rhsReference->name = node->typeName;
            node->rhsReference->generics = node->generics;
        }
        /* `let c: Light.Color`, a nested type, is written as `let c: light.color`
         * is, a member read. Resolution tells them apart. */
        if (slot && node->kind == RangeNodeLet && !node->typeName && node->itemCount == 1 && !parser->failed && atLineEnd(parser)) {
            const RangeNode *path = node->items[0]->a;
            size_t length = 0;
            const RangeNode *root = path;
            while (root && root->kind == RangeNodeMemberAccess && root->name && !root->itemCount && !root->generics) {
                length += strlen(root->name) + 1;
                root = root->a;
            }
            if (path && path->kind == RangeNodeMemberAccess && root && root->kind == RangeNodeName && root->name
                && !root->generics && !slotBodyDeclares(parser, root->name)) {
                length += strlen(root->name) + 1;
                char *name = rangeArenaAllocate(parser->arena, length);
                name[length - 1] = 0;
                size_t end = length - 1;
                for (const RangeNode *part = path; part; part = part->kind == RangeNodeMemberAccess ? part->a : NULL) {
                    size_t size = strlen(part->name);
                    memcpy(name + end - size, part->name, size);
                    end -= size;
                    if (end) name[--end] = '.';
                }
                RangeNode *parameter = rangeNodeCreate(parser->arena, RangeNodeParameter, parser->path, nameToken.line, nameToken.column);
                parameter->name = node->name;
                parameter->flags = RangeFlagOpen;
                parameter->b = rangeNodeCreate(parser->arena, RangeNodeName, parser->path, rhsToken.line, rhsToken.column);
                parameter->b->name = name;
                parameter->rhsStart = node->rhsStart;
                parameter->rhsEnd = node->rhsEnd;
                return parameter;
            }
        }
        /* A type and no value, at a function's top: an open slot. A bare
         * name may be a value instead, which the lines above decide when
         * they declare it and resolution when a member does. */
        if (slot && node->kind == RangeNodeLet && node->typeName && *node->typeName && !(node->flags & RangeFlagApplication)
            && node->itemCount == 0 && !parser->failed && !(node->rhsReference && slotBodyDeclares(parser, node->typeName))) {
            RangeNode *parameter = rangeNodeCreate(parser->arena, RangeNodeParameter, parser->path, nameToken.line, nameToken.column);
            parameter->name = node->name;
            parameter->flags = node->flags | (node->rhsReference ? RangeFlagOpen : 0);
            parameter->b = rangeNodeCreate(parser->arena, RangeNodeName, parser->path, nameToken.line, nameToken.column);
            parameter->b->name = node->typeName;
            parameter->b->generics = node->generics;
            parameter->rhsStart = node->rhsStart;
            parameter->rhsEnd = node->rhsEnd;
            return parameter;
        }
        return node;
    }
    if (parserAt(parser, "extension")) {
        parserFail(parser, &parser->current, "extension is a top-level declaration");
        return NULL;
    }
    if (parserAt(parser, "for")) return parseFor(parser);
    if (parserAt(parser, "break") || parserAt(parser, "continue")) {
        RangeNode *node = parserNode(parser, parserAt(parser, "break") ? RangeNodeBreak : RangeNodeContinue);
        parserAdvance(parser);
        return node;
    }
    if (parserAt(parser,"return") && parser->reference) {
        /* `return Element` in a block C implements names the type it gives. */
        RangeNode **given = parser->reference;
        RangeToken at = parser->current;
        parserAdvance(parser);
        if (*given) { parserFail(parser, &at, "a block C or a library implements names one type it gives"); return NULL; }
        if (parser->macroDepth && parserAt(parser, "#")) {
            parser->conditionDepth += 1;
            *given = parseTypeSplice(parser);
            parser->conditionDepth -= 1;
        } else {
            int typeFlags = 0;
            RangeNode *generics = NULL;
            const char *name = parseTypeName(parser, &typeFlags, &generics);
            *given = rangeNodeCreate(parser->arena, RangeNodeName, parser->path, at.line, at.column);
            (*given)->name = name;
            (*given)->generics = generics;
            (*given)->flags = typeFlags;
        }
        return NULL;
    }
    if (parserAt(parser,"return")) {
        RangeNode *node = parserNode(parser,RangeNodeReturn);
        parserAdvance(parser);
        /* A return's value starts on its own line: `found = .absent -> return`
         * followed by another line returns nothing. */
        int ends = parserAt(parser,"}") || parserAt(parser,",") || parserAt(parser,";") || parserAtKind(parser,RangeTokenEnd)
            || newlineBefore(parser);
        if (!ends) node->a = parseExpression(parser,0);
        // A block may be an operand or argument, but not the whole return value.
        if (node->a && node->a == parser->lastValueBlock)
            parserFailAt(parser,node,"return does not take a value block; write branches directly and return the fallback value");
        return node;
    }
    if (parserAt(parser, "->")) return parseConditionless(parser);
    /* A statement's leading expression may be a branch's condition, whose
     * case tests bind names for its action; a `->` on the next line starts
     * a branch of its own. */
    RangeNode *bindings = parserNode(parser, RangeNodeBlock);
    bindings->name = "bindings";
    parser->loopHead = 1;
    RangeNode *target = parseCondition(parser, 0, bindings);
    parser->loopHead = 0;
    if (!parser->failed && target && parserAt(parser, "->") && !newlineBefore(parser)) return parseBranch(parser, target, bindings);
    if (!parser->failed && bindings->itemCount) {
        parserFailAt(parser, bindings->items[0], "'let %s' binds a name only in the condition of a branch",
                     bindings->items[0]->name);
        return NULL;
    }
    /* A condition followed by a block on its line declares how the
     * condition behaves: the block runs again while it holds, as in
     * `i < count { i: i + 1 }`, and `true { … }` runs until it leaves.
     * A closure passed to a call names its parameters, `{ x in … }`, so a
     * block without them after a value is never one. */
    if (!parser->failed && target && parserAt(parser, "{") && !newlineBefore(parser)) {
        RangeNode *node = rangeNodeCreate(parser->arena, RangeNodeWhile, parser->path, target->line, target->column);
        node->a = target;
        node->b = parseBlock(parser);
        return node;
    }
    if (parserAt(parser, ":")) {
        RangeNode *node = parserNode(parser, RangeNodeAssign);
        parserAdvance(parser);
        node->a = target;
        node->b = parseExpression(parser, 0);
        return node;
    }
    if (!closure) rejectComparisonStatement(parser, target);
    RangeNode *node = parserNode(parser, RangeNodeExpressionStatement);
    node->a = target;
    /* A closure's one expression is its value, and a macro's is its result. */
    node->integer = closure || parser->macroDepth ? 0 : plainValue(target) ? 1 : target && target->kind == RangeNodeCall ? 3 : 0;
    return node;
}

static RangeNode *parseBlock(RangeParser *parser)
{
    RangeNode *node = parserNode(parser, RangeNodeBlock);
    node->spanStart = parser->current.offset + parser->current.length;
    int slots = parser->slotLines;
    RangeNode *outerBody = parser->slotBody;
    parser->slotLines = 0;
    if (slots && parser->macroSlots) { parser->macroTop = node; parser->macroSlots = 0; }
    parserExpect(parser, "{");
    while (!parser->failed && !parserAt(parser, "}")
           && !parserAtKind(parser, RangeTokenEnd)) {
        if (node->itemCount) parseLineSeparator(parser, "statements");
        if (parser->failed) break;
        parser->slotLines = slots;
        parser->slotBody = slots ? node : NULL;
        /* `function add<T> { … }`: a function declared inside this block.
         * A bare name before a block is a condition, as `running { … }`
         * and `true { … }` are. */
        int word = declarationWord(parser);
        if (word == 3) {
            parser->slotLines = 0;
            rangeNodeAppend(parser->arena, node, parseWorded(parser, word, parserNode(parser, RangeNodeAttribute), NULL));
            continue;
        }
        if (word) {
            parserFail(parser, &parser->current, "a block that runs declares functions; a construct or an enum is declared outside it");
            break;
        }
        if (declares(parser, 0) && !rangeTokenIs(parserPeek(parser), "{")) { failBareDeclaration(parser); break; }
        RangeNode *statement = parseStatement(parser);
        parser->slotLines = 0;
        if (statement) rangeNodeAppend(parser->arena, node, statement);
    }
    parser->slotBody = outerBody;
    node->spanEnd = parser->current.offset;
    parserExpect(parser, "}");
    return node;
}

/* A type parameter's constraint: macro types and declared types, as many as
 * are written, joined by `|` (what all share) and `&` (both faces), `&`
 * binding tighter, as in logic; parentheses group. A macro type is a name
 * flagged as one, and a declared type a name as any written type; `&` and
 * `|` are binary nodes, a holding the left side and b the right. A type is
 * one declaration, so `&` joins macro types alone. */
static RangeNode *parseConstraint(RangeParser *parser);

static RangeNode *parseConstraintTerm(RangeParser *parser)
{
    if (parserAt(parser, "(")) {
        parserAdvance(parser);
        RangeNode *inner = parseConstraint(parser);
        parserExpect(parser, ")");
        return inner;
    }
    RangeNode *atom = parserNode(parser, RangeNodeName);
    if (parser->current.kind == RangeTokenName) {
        atom->name = parseNominal(parser, &atom->flags, &atom->generics);
        return atom;
    }
    if (!parserAt(parser, "@") || parserPeek(parser)->kind != RangeTokenName) {
        parserFail(parser, &parser->current, "a type parameter's constraint is made of macro types and type names, "
                   "as in <T: @integer | Float>");
        return atom;
    }
    parserAdvance(parser);
    atom->name = parserExpectName(parser);
    atom->flags = RangeFlagMacroType;
    return atom;
}

/* The first declared type a constraint names; NULL when it names macro types alone. */
static const RangeNode *constraintType(const RangeNode *constraint)
{
    if (!constraint) return NULL;
    if (constraint->kind == RangeNodeName) return constraint->flags & RangeFlagMacroType ? NULL : constraint;
    const RangeNode *left = constraintType(constraint->a);
    return left ? left : constraintType(constraint->b);
}

static RangeNode *parseConstraintJoined(RangeParser *parser, const char *symbol, RangeNode *(*side)(RangeParser *))
{
    RangeNode *left = side(parser);
    while (!parser->failed && parserAt(parser, symbol)) {
        RangeNode *joined = parserNode(parser, RangeNodeBinary);
        joined->name = rangeArenaIntern(parser->arena, symbol, strlen(symbol));
        parserAdvance(parser);
        joined->a = left;
        joined->b = side(parser);
        left = joined;
        const RangeNode *type = strcmp(symbol, "&") ? NULL : constraintType(joined);
        if (type && !parser->failed)
            parserFail(parser, &parser->current, "& asks for a type that applies both macros, as in @a & @b, and %s is one type; "
                       "a type is joined with |", type->name);
    }
    return left;
}

static RangeNode *parseConstraintAll(RangeParser *parser)
{
    return parseConstraintJoined(parser, "&", parseConstraintTerm);
}

static RangeNode *parseConstraint(RangeParser *parser)
{
    return parseConstraintJoined(parser, "|", parseConstraintAll);
}

/* Whether what follows a generic's `:` is a constraint: it starts with a
 * macro type or a group, or joins types with `|` or `&` before it ends. */
static int startsConstraint(RangeParser *parser)
{
    RangeParser probe = *parser;
    parserAdvance(&probe);
    if (parserAt(&probe, "@") || parserAt(&probe, "(")) return 1;
    for (int depth = 0; !probe.failed && probe.current.kind != RangeTokenEnd; parserAdvance(&probe)) {
        if (parserAt(&probe, "<") || parserAt(&probe, "(")) ++depth;
        else if (parserAt(&probe, "{") || parserAt(&probe, "}")) return 0;
        else if (!depth && (parserAt(&probe, "|") || parserAt(&probe, "&"))) return 1;
        else if (!depth && (parserAt(&probe, ",") || parserAt(&probe, ">") || parserAt(&probe, "="))) return 0;
        else if (parserAt(&probe, ">") || parserAt(&probe, ")")) --depth;
    }
    return 0;
}

/* What a head's `< >` holds is fixed before the program runs. A value
 * generic is a name and, after `:`, its default or its type: `<bits: 64>`,
 * `<n: Int>`; its node is a Let. A type parameter is a bare name and its own
 * node kind; after `:` it has a constraint, and its a holds it: `<T:
 * @integer>`, `<T: Int | Float>`. One type's name alone is a value's type. */
static RangeNode *parseGenericMembers(RangeParser *parser)
{
    RangeNode *list = parserNode(parser, RangeNodeBlock);
    list->name = "genericMembers";
    list->spanStart = parser->current.offset;
    parserExpect(parser, "<");
    if (parserAt(parser, ">")) parserFail(parser, &parser->current, "generic members cannot be empty");
    while (!parser->failed && !parserAt(parser, ">")) {
        RangeNode *member = parserNode(parser, RangeNodeLet);
        if (parserAt(parser, "let") || parserAt(parser, "state") || parserAt(parser, "derived") || parserAt(parser, "binding")) {
            parserFail(parser, &parser->current, "what stands in < > is fixed before the program runs and is no member: "
                       "a value generic is its name and its value or type, as in <bits: 64> or <n: Int>");
            break;
        }
        member->name = parserExpectName(parser);
        if (strcmp(member->name, "_") == 0)
            parserFail(parser, &parser->current, "generic members require a single named identity");
        int value = parserAt(parser, ":") && !startsConstraint(parser);
        if (!value) {
            member->kind = RangeNodeTypeParameter;
            if (parserAt(parser, ":")) {
                parserAdvance(parser);
                member->a = parseConstraint(parser);
                // `<T: @a, @b>` could mean either combination.
                if (parserAt(parser, ",") && rangeTokenIs(parserPeek(parser), "@"))
                    parserFail(parser, &parser->current, "a type parameter takes one constraint; combine macros "
                               "with & (both faces) or | (what both share)");
            }
            /* `<Element: @float = Float<bits: 32>>`: the type a use that
             * names none gets. */
            if (parserAt(parser, "=")) {
                parserAdvance(parser);
                parser->genericDepth += 1;
                member->b = parseExpression(parser, 0);
                parser->genericDepth -= 1;
                if (member->b && member->b->kind != RangeNodeName)
                    parserFail(parser, &parser->current, "a type parameter's default is a type");
            }
            rangeNodeAppend(parser->arena, list, member);
            parseSeparator(parser, ">", "generic members");
            continue;
        }
        parserExpect(parser, ":");
        member->rhsStart = parser->current.offset;
        parser->genericDepth += 1;
        member->a = parseExpression(parser, 0);
        parser->genericDepth -= 1;
        member->rhsEnd = parser->previousEnd;
        /* `<n: Int>` names the value's type: a requirement, written at
         * each use, as a member's `let n: Int` is. `<n: 2>` is a default. */
        if (member->a && member->a->kind == RangeNodeName) {
            member->typeName = member->a->name;
            member->generics = member->a->generics;
            if (!member->generics) member->rhsReference = member->a;
            member->a = NULL;
        }
        rangeNodeAppend(parser->arena, list, member);
        parseSeparator(parser, ">", "generic members");
    }
    parserExpect(parser, ">");
    list->spanEnd = parser->previousEnd;
    return list;
}

/* ---- declarations ---------------------------------------------------- */

static const char *const declarableOperators[] = {"=", "+", "-", "*", "/", "%", "<", ">", "<=", ">=", "!", "&", "|", NULL};

/* Whether a declaration starts here: `Name { … }`, `Name<T> { … }`, or with
 * `operators`, `= { … }`. A call has `()`, or passes a closure, whose block
 * opens with `name in`. */
static int declares(const RangeParser *parser, int operators)
{
    static const char *const words[] = {"return", "for", "break", "continue", "let", "state", "derived",
                                        "binding", "macro", "extension", "case", "in", NULL};
    RangeParser probe = *parser;
    if (probe.current.kind == RangeTokenSymbol) {
        int found = operators && parserAt(&probe, "!=");
        for (size_t i = 0; operators && declarableOperators[i] && !found; ++i) found = parserAt(&probe, declarableOperators[i]);
        if (!found) return 0;
    } else if (probe.current.kind != RangeTokenName) return 0;
    else for (size_t i = 0; words[i]; ++i) if (parserAt(&probe, words[i])) return 0;
    parserAdvance(&probe);
    /* Where only a declaration can stand, `name(` is one with a parameter list. */
    if (operators > 1 && parserAt(&probe, "(")) return 1;
    if (parserAt(&probe, "<")) {
        int angle = 0;
        do {
            if (parserAt(&probe, "<")) ++angle;
            else if (parserAt(&probe, ">")) --angle;
            else if (parserAt(&probe, "{") || parserAt(&probe, "}") || parserAt(&probe, ";")) return 0;
            parserAdvance(&probe);
        } while (angle > 0 && !probe.failed && !parserAtKind(&probe, RangeTokenEnd));
    }
    return parserAt(&probe, "{") && !startsClosure(&probe);
}

/* A declaration is led by its word: `construct Point { … }` says what
 * something consists of, `enum Direction { … }` what it can be, and
 * `function add { … }` a piece of execution. Gives 1, 2 or 3 where one of
 * them leads a declaration here, and 0 otherwise. */
static int declarationWord(RangeParser *parser)
{
    if (parser->current.kind != RangeTokenName) return 0;
    const RangeToken *next = parserPeek(parser);
    if (parserAt(parser, "construct")) return next->kind == RangeTokenName || (parser->macroDepth && rangeTokenIs(next, "#")) ? 1 : 0;
    if (parserAt(parser, "enum")) return next->kind == RangeTokenName ? 2 : 0;
    if (!parserAt(parser, "function")) return 0;
    if (next->kind == RangeTokenName) return 3;
    if (rangeTokenIs(next, "!=")) return 3;
    for (size_t i = 0; declarableOperators[i]; ++i) if (rangeTokenIs(next, declarableOperators[i])) return 3;
    return 0;
}

static RangeNode *parseWorded(RangeParser *parser, int word, RangeNode *attributes, const char *receiver)
{
    parserAdvance(parser);
    if (word == 3) return parseFunction(parser, attributes, receiver);
    if (word == 2) return parseEnum(parser, attributes);
    return parseConstruct(parser, attributes);
}

static void failBareDeclaration(RangeParser *parser)
{
    parserFail(parser, &parser->current, "a declaration is led by its word, as in construct Point { }, enum Direction { } "
               "or function add { }");
}

static RangeNode *parseFunction(RangeParser *parser, RangeNode *attributes,
                                const char *receiver)
{
    RangeNode *node = parserNode(parser, RangeNodeFunction);
    /* `+ { let other: T;  return … }` declares the function `a + b`
     * calls on a's type, and `- { return … }` the one `-a` calls:
     * the operator symbol is the function's name. `!=` is the negation of `=` and `..<` the
     * @interval sugar, so neither is declared. */
    const char *const *declarable = declarableOperators;
    if (parser->current.kind == RangeTokenSymbol && !parserAt(parser, "(")) {
        for (size_t i = 0; declarable[i] && !node->name; ++i)
            if (parserAt(parser, declarable[i])) node->name = rangeArenaIntern(parser->arena, declarable[i], strlen(declarable[i]));
        if (!node->name) {
            parserFail(parser, &parser->current,
                       parserAt(parser, "!=") ? "operator '!=' cannot be declared: it is the negation of '='"
                       : "operator '%.*s' cannot be declared as a function",
                       (int)parser->current.length, parser->current.text);
            return node;
        }
        parserAdvance(parser);
    } else node->name = parserExpectName(parser);
    if (parserAt(parser, "<")) node->generics = parseGenericMembers(parser);
    node->typeName = receiver;
    node->c = attributes;
    if (attributesContain(attributes, "extern")) node->flags |= RangeFlagExtern;
    if (attributesContain(attributes, "builtin")) node->flags |= RangeFlagBuiltin;
    if (parserAt(parser, "(")) {
        parserFail(parser, &parser->current, "a function has no parameter list: its open slots are lines of its body, "
                   "as in function %s { let value: Int }", node->name);
        return node;
    }
    if (parserAt(parser, "{")) {
        parser->slotLines = 1;
        /* What C or a library implements gives the type its `return` names. */
        RangeNode *given = NULL;
        RangeNode **outer = parser->reference;
        parser->reference = node->flags & (RangeFlagExtern | RangeFlagBuiltin) ? &given : NULL;
        RangeNode *body = parseBlock(parser);
        parser->reference = outer;
        if (given) node->b = given;
        parser->slotLines = 0;
        /* The open slots are the function's parameters, in their order; the
         * other lines are its body. An open slot whose type is a bare name
         * keeps how many lines stood before it, should it be a copy. */
        size_t kept = 0;
        for (size_t i = 0; i < body->itemCount; ++i) {
            RangeNode *line = body->items[i];
            if (line->kind != RangeNodeParameter) { body->items[kept++] = line; continue; }
            line->integer = (long long)kept;
            rangeNodeAppend(parser->arena, node, line);
        }
        body->itemCount = kept;
        outcomeAtEnd(parser, body);
        /* A declaration C or a library implements states its slots alone. */
        node->a = kept || !(node->flags & (RangeFlagExtern | RangeFlagBuiltin)) ? body : NULL;
    } else parserFail(parser, &parser->current, "'%s' is declared by its block, as in function %s { }", node->name, node->name);
    return node;
}

/* `case` leads a name of an enum. Fails where it stands before a name in
 * a block that is not an enum's. */
static int caseWord(RangeParser *parser)
{
    if (!parserAt(parser, "case") || parserPeek(parser)->kind != RangeTokenName) return 0;
    parserFail(parser, &parser->current, "a case is one of an enum's names, as in enum Direction { case north }");
    return 1;
}

/* Members, functions, and nested constructs; extensions share this body.
 * receiver names the owner of member functions, when known while parsing. */
/* One line of a construct's body, after its attributes: a nested construct
 * or enum, or a value. Returns 0 when parsing stops. */
static int parseMember(RangeParser *parser, RangeNode *node, const char *receiver, RangeNode *memberAttributes)
{
    const char *owner = receiver ? receiver : "extension";
    /* `@environment spacing: Spacing` reads what the nearest member of type
     * Spacing above provides: a let of Spacing, Spacing() until given. */
    RangeNodeKind declared;
    if (environmentAttribute(memberAttributes) && valueDeclarationKind(parser, &declared)) {
        parserFail(parser, &parser->current, "a member reading the environment is written @environment name: Type");
        return 0;
    }
    if (environmentAttribute(memberAttributes) && parser->current.kind == RangeTokenName && !declarationWord(parser) && !declares(parser, 1)) {
        RangeNode *member = parserNode(parser, RangeNodeLet);
        memberAttributes->itemCount -= 1;
        member->c = memberAttributes;
        member->name = parserExpectName(parser);
        member->environment = member->name;
        if (!parserAt(parser, ":")) {
            parserFailAt(parser, member, "the @environment member '%s' needs a type, as in @environment %s: Spacing",
                         member->name, member->name);
            return 0;
        }
        parserAdvance(parser);
        int typeFlags = 0;
        member->typeName = parseTypeName(parser, &typeFlags, &member->generics);
        member->flags |= typeFlags | RangeFlagApplication;
        rangeNodeAppend(parser->arena, node, member);
        return !parser->failed;
    }
    if (environmentAttribute(memberAttributes) && parserAt(parser, "{")) {
        parserFail(parser, &parser->current, "@environment marks a construct, as in @environment construct Spacing { }, "
                   "or reads a member, as in @environment spacing: Spacing");
        return 0;
    }
    int word = declarationWord(parser);
    if (word) {
        rangeNodeAppend(parser->arena, node, parseWorded(parser, word, memberAttributes, receiver));
        return 1;
    }
    if (declares(parser, 1)) { failBareDeclaration(parser); return 0; }
    if (caseWord(parser)) return 0;
    // `#members` in an emitted construct or extension: the declarations the
    // macro local holds as text, read where the macro emits them.
    if (parserAt(parser, "#") && parserPeek(parser)->kind == RangeTokenName && (!memberAttributes || !memberAttributes->itemCount)) {
        RangeNode *splice = parserNode(parser, RangeNodeEnvironment);
        parserAdvance(parser);
        splice->name = parserSpliceName(parser);
        rangeNodeAppend(parser->arena, node, splice);
        return 1;
    }
    RangeNodeKind kind;
    if (!valueDeclarationKind(parser, &kind)) {
        parserFail(parser, &parser->current,
                   "expected a member declaration in construct %s, found '%.*s'",
                   owner, (int)parser->current.length, parser->current.text);
        return 0;
    }
    RangeNode *member = parserNode(parser, kind);
    member->c = memberAttributes;
    if (attributesContain(memberAttributes, "many")) member->flags |= RangeFlagMany;
    parserAdvance(parser);
    member->name = parserExpectMemberName(parser, member);
    if (!parserAt(parser, ":") && kind == RangeNodeLet) {
        rangeNodeAppend(parser->arena, node, member);
        return 1;
    }
    parserExpect(parser, ":");
    // `let views: @environment` holds any @environment value; a name written
    // after it, as in `let spacing: @environment Spacing` or
    // `let lens: @environment.lens`, is not a type.
    if (parserAt(parser, "@") && parserPeek(parser)->kind == RangeTokenName
        && rangeTokenIs(parserPeek(parser), "environment")) {
        RangeParser probe = *parser;
        parserAdvance(&probe);
        parserAdvance(&probe);
        if ((probe.current.kind == RangeTokenName || parserAt(&probe, ".")) && probe.current.line == parser->current.line) {
            parserFail(parser, &parser->current, "a member reading the environment is written @environment %s: Type, "
                       "where Type is marked @environment", member->name);
            return 0;
        }
    }
    member->rhsStart = parser->current.offset;
    RangeToken rhsToken = parser->current;
    int typeFlags = 0;
    if (rejectStoredFunctionType(parser)) return 0;
    if (atTypePosition(parser)) {
        member->typeName = parseTypeName(parser, &typeFlags, &member->generics);
        member->flags |= typeFlags;
    } else {
        /* Inferred member type: the initialiser stands in the type
         * position, as in `let author: "George"`. */
        member->typeName = NULL;
        RangeNode *argument = parserNode(parser, RangeNodeArgument);
        argument->a = parseExpression(parser, 0);
        rangeNodeAppend(parser->arena, member, argument);
        member->rhsEnd = parser->previousEnd;
        rangeNodeAppend(parser->arena, node, member);
        return 1;
    }
    if (parserAt(parser, "{")) {
        member->a = parseBlock(parser);
    } else if (parserAt(parser, "(")) {
        member->flags |= RangeFlagApplication;
        parseArgumentList(parser, member);
    }
    member->rhsEnd = parser->previousEnd;
    if (member->typeName && !member->a && !member->itemCount && !member->flags) {
        member->rhsReference = rangeNodeCreate(parser->arena, RangeNodeName,
            parser->path, rhsToken.line, rhsToken.column);
        member->rhsReference->name = member->typeName;
        member->rhsReference->generics = member->generics;
    }
    rangeNodeAppend(parser->arena, node, member);
    return 1;
}

/* `import Math` or `import View, Math` at the parser, a name after `import`
 * on its line: each name is kept in the owner's annotations. Returns 0 when
 * `import` is not followed by a name on its line. */
static int parseImport(RangeParser *parser, RangeNode *owner)
{
    RangeParser probe = *parser;
    parserAdvance(&probe);
    if (probe.current.kind != RangeTokenName || probe.current.line != parser->current.line) return 0;
    parserAdvance(parser);
    if (!owner->annotations) owner->annotations = parserNode(parser, RangeNodeBlock);
    for (;;) {
        RangeNode *imported = parserNode(parser, RangeNodeName);
        imported->name = parserExpectName(parser);
        rangeNodeAppend(parser->arena, owner->annotations, imported);
        if (parser->failed || !parserAt(parser, ",")) return 1;
        parserAdvance(parser);
    }
}

/* A construct's body. `import View, Math` in it names what the construct
 * imports, for the macros applied to it to read (`@project`, Language/Macros). */
static void parseConstructBody(RangeParser *parser, RangeNode *node, const char *receiver)
{
    parserExpect(parser, "{");
    size_t imports = 0;
    for (size_t members = node->itemCount; !parser->failed && !parserAt(parser, "}"); ) {
        if (node->itemCount + imports > members) parseLineSeparator(parser, "declarations");
        if (parser->failed) break;
        if (node->kind == RangeNodeConstruct && parserAt(parser, "import") && parseImport(parser, node)) {
            ++imports;
            continue;
        }
        RangeNode *attributes = parseAttributes(parser);
        if (!parseMember(parser, node, receiver, attributes)) break;
    }
    parserExpect(parser, "}");
}

static RangeNode *parseConstruct(RangeParser *parser, RangeNode *attributes)
{
    RangeNode *node = parserNode(parser, RangeNodeConstruct);
    node->name = parser->macroDepth ? parserExpectMemberName(parser, node) : parserExpectName(parser);
    if (parserAt(parser, "<")) node->generics = parseGenericMembers(parser);
    // `@environment construct Spacing { }` marks Spacing a thing the environment
    // carries. The attribute stays: Spacing applies the builtin macro
    // environment, so @environment is a macro type holding any of them.
    if (environmentAttribute(attributes)) node->flags |= RangeFlagEnvironment;
    node->c = attributes;
    if (parserAt(parser, "{")) parseConstructBody(parser, node, node->name);
    return node;
}

/* `extension Name { … }` adds construct members to the declaration it names.
 * Inside #graph, the subject may be a splice such as `#target.name`. Macro
 * applications written on the extension apply to that declaration. */
static RangeNode *parseExtension(RangeParser *parser, RangeNode *attributes)
{
    RangeNode *node = parserNode(parser, RangeNodeExtension);
    node->c = attributes;
    parserExpect(parser, "extension");
    parser->conditionDepth += 1;
    node->a = parseExpression(parser, 0);
    parser->conditionDepth -= 1;
    RangeNode *root = node->a;
    while (root && (root->kind == RangeNodeMemberAccess || root->kind == RangeNodeCall)) root = root->a;
    if (node->a && node->a->kind == RangeNodeName && !node->a->generics) {
        node->name = node->a->name;
        node->a->integer = 0; /* names a declaration; no literal rule reads it */
    } else if (!root || root->kind != RangeNodeEnvironment)
        parserFail(parser, &parser->current, "extension requires a declaration name");
    parseConstructBody(parser, node, node->name);
    return node;
}

/* `enum Direction { case north: "N", south: "S" }`: each name has its fixed value,
 * and `direction.value` reads it: the declaration gets the function
 *
 *     value { Direction = .north -> return "N";  return "S" }
 *
 * so its returns give one type, and equality and branches still go by the
 * name. Every name has a fixed value, or none does. */
static void fixedValues(RangeParser *parser, RangeNode *node)
{
    size_t names = 0, valued = 0;
    RangeNode *last = NULL;
    for (size_t i = 0; i < node->itemCount; ++i) {
        RangeNode *entry = node->items[i];
        if (entry->kind != RangeNodeEnumCase) continue;
        names += 1;
        if (entry->a) { valued += 1; last = entry; }
    }
    if (!valued || parser->failed) return;
    if (valued != names) {
        parserFailAt(parser, last, "every name of %s has a fixed value, or none does", node->name);
        return;
    }
    RangeArena *arena = parser->arena;
    RangeNode *function = rangeNodeCreate(arena, RangeNodeFunction, last->path, last->line, last->column);
    function->name = "value";
    function->typeName = node->name;
    function->c = rangeNodeCreate(arena, RangeNodeAttribute, last->path, last->line, last->column);
    RangeNode *body = rangeNodeCreate(arena, RangeNodeBlock, last->path, last->line, last->column);
    for (size_t i = 0; i < node->itemCount; ++i) {
        RangeNode *entry = node->items[i];
        if (entry->kind != RangeNodeEnumCase) continue;
        RangeNode *leave = rangeNodeCreate(arena, RangeNodeReturn, entry->a->path, entry->a->line, entry->a->column);
        leave->a = entry->a;
        entry->a = NULL;
        if (entry == last) { rangeNodeAppend(arena, body, leave); break; }
        RangeNode *subject = rangeNodeCreate(arena, RangeNodeName, entry->path, entry->line, entry->column);
        subject->name = node->name;
        subject->integer = RangeNameRead;
        RangeNode *named = rangeNodeCreate(arena, RangeNodeCase, entry->path, entry->line, entry->column);
        named->name = entry->name;
        RangeNode *test = rangeNodeCreate(arena, RangeNodeBinary, entry->path, entry->line, entry->column);
        test->name = "=";
        test->a = subject;
        test->b = named;
        RangeNode *branch = rangeNodeCreate(arena, RangeNodeSwitch, entry->path, entry->line, entry->column);
        branch->c = rangeNodeCreate(arena, RangeNodeBlock, entry->path, entry->line, entry->column);
        branch->c->name = "subjects";
        RangeNode *arm = rangeNodeCreate(arena, RangeNodeSwitchCase, entry->path, entry->line, entry->column);
        RangeNode *row = rangeNodeCreate(arena, RangeNodePattern, entry->path, entry->line, entry->column);
        row->integer = RangePatternRow;
        row->c = rangeNodeCreate(arena, RangeNodeBlock, entry->path, entry->line, entry->column);
        row->c->name = "bindings";
        row->b = test;
        checkCondition(parser, row->b, row->c, 0);
        arm->c = row->c;
        rangeNodeAppend(arena, arm, row);
        arm->b = rangeNodeCreate(arena, RangeNodeBlock, entry->path, entry->line, entry->column);
        rangeNodeAppend(arena, arm->b, leave);
        rangeNodeAppend(arena, branch, arm);
        RangeNode *rest = rangeNodeCreate(arena, RangeNodeSwitchCase, entry->path, entry->line, entry->column);
        rest->flags |= RangeFlagLiteral | RangeFlagImplicit;
        rest->b = rangeNodeCreate(arena, RangeNodeBlock, entry->path, entry->line, entry->column);
        rangeNodeAppend(arena, branch, rest);
        rangeNodeAppend(arena, body, branch);
    }
    function->a = body;
    rangeNodeAppend(arena, node, function);
}

/* `enum Direction { case north, east … }`: the names of a declaration, one of which
 * each value is, beside its functions and nested declarations. A name's
 * slots are Let fields: a labeled one is named by its label, one without a
 * name by its position ("0", "1", …). */
static RangeNode *parseEnum(RangeParser *parser, RangeNode *attributes)
{
    RangeNode *node = parserNode(parser, RangeNodeEnum);
    node->name = parserExpectName(parser);
    if (parserAt(parser, "<")) node->generics = parseGenericMembers(parser);
    node->c = attributes;
    parserExpect(parser, "{");
    long long ordinal = 0;
    while (!parser->failed && !parserAt(parser, "}")) {
        if (node->itemCount) parseLineSeparator(parser, "declarations");
        if (parser->failed) break;
        RangeNode *memberAttributes = parseAttributes(parser);
        int word = declarationWord(parser);
        if (word) {
            rangeNodeAppend(parser->arena, node, parseWorded(parser, word, memberAttributes, node->name));
            continue;
        }
        if (declares(parser, 1)) { failBareDeclaration(parser); break; }
        /* `case north`, `case north, south`: `case` leads a name, and a
         * `,` goes on with the next. */
        if (!parserAt(parser, "case")) {
            parserFail(parser, &parser->current, "an enum holds its names, each led by case, as in case north, "
                       "and functions; found '%.*s'", (int)parser->current.length, parser->current.text);
            break;
        }
        parserAdvance(parser);
        if (memberAttributes->itemCount)
            parserFail(parser, &parser->current, "a declaration's names do not take macro applications");
        if (parser->current.kind != RangeTokenName) {
            parserFail(parser, &parser->current, "expected a name after case in %s, found '%.*s'",
                       node->name, (int)parser->current.length, parser->current.text);
            break;
        }
        for (;;) {
            RangeNode *entry = parserNode(parser, RangeNodeEnumCase);
            entry->name = parserExpectName(parser);
            entry->integer = ordinal++;
            /* A name may carry a value after ':', as a member does: a type
             * is a slot of that type, `present: Wrapped`; a block of `let`
             * lines is named slots, `circle: { let radius: Float }`, since
             * a block declares slots and parentheses fill them; a value,
             * `north: "N"`, is the one the name always has. */
            if (parserAt(parser, "("))
                parserFail(parser, &parser->current,
                           "a name carries its slot after ':', as in %s: Int", entry->name);
            if (!parser->failed && parserAt(parser, ":")) {
                parserAdvance(parser);
                if (parserAt(parser, "(") && !rejectStoredFunctionType(parser))
                    parserFail(parser, &parser->current, "a name's slots are declared in a block, as in %s: { let reason: String }; "
                               "parentheses fill them, as in %s.%s(reason: \"x\")", entry->name, node->name, entry->name);
                if (!parser->failed && !parserAt(parser, "{") && !atTypePosition(parser)) {
                    entry->a = parseExpression(parser, 0);
                    rangeNodeAppend(parser->arena, node, entry);
                    if (!parserAt(parser, ",")) break;
                    parserAdvance(parser);
                    continue;
                }
                int grouped = !parser->failed && parserAt(parser, "{");
                if (grouped) {
                    parserAdvance(parser);
                    if (parserAt(parser, "}")) parserFail(parser, &parser->current, "a block of slots needs at least one slot; omit the ':'");
                }
                if (!parser->failed) do {
                    RangeNode *field = parserNode(parser, RangeNodeLet);
                    if (grouped) {
                        if (entry->itemCount) parseLineSeparator(parser, "payload slots");
                        if (parser->failed || parserAt(parser, "}")) break;
                        if (!parserAt(parser, "let")) {
                            parserFail(parser, &parser->current, "a payload's slot is declared as let name: Type");
                            break;
                        }
                        parserAdvance(parser);
                        field->line = parser->current.line;
                        field->column = parser->current.column;
                        field->name = parserExpectName(parser);
                        /* `let _: Int` is a slot without a name, filled by its position. */
                        if (strcmp(field->name, "_") == 0) {
                            char position[24];
                            snprintf(position, sizeof(position), "%zu", entry->itemCount);
                            field->name = rangeArenaIntern(parser->arena, position, strlen(position));
                        }
                        parserExpect(parser, ":");
                    } else field->name = "0";
                    field->rhsStart = parser->current.offset;
                    int typeFlags = 0;
                    field->typeName = parseTypeName(parser, &typeFlags, &field->generics);
                    field->flags |= typeFlags;
                    field->rhsEnd = parser->previousEnd;
                    rangeNodeAppend(parser->arena, entry, field);
                } while (grouped && !parser->failed && !parserAt(parser, "}"));
                if (grouped && !parser->failed && entry->itemCount == 1 && strcmp(entry->items[0]->name, "0") == 0)
                    parserFailAt(parser, entry->items[0], "one slot without a name is written as its type, as in %s: %s",
                                 entry->name, entry->items[0]->typeName);
                if (grouped) parserExpect(parser, "}");
            }
            rangeNodeAppend(parser->arena, node, entry);
            if (!parserAt(parser, ",")) break;
            parserAdvance(parser);
        }
    }
    parserExpect(parser, "}");
    fixedValues(parser, node);
    return node;
}

/* Macro declarations are parsed in full: parameters with defaults, the target
 * and result type positions, and the body as a real block. Macro bodies are
 * compile-time programs: they may read #target, emit #graph blocks, and end
 * in a bare implicit result. Nothing here is retained as a raw span. */
static RangeNode *parseMacro(RangeParser *parser, RangeNode *attributes)
{
    RangeNode *node = parserNode(parser, RangeNodeMacro);
    parserExpect(parser, "macro");
    node->name = parserExpectName(parser);
    if (parserAt(parser, "<")) node->generics = parseGenericMembers(parser);
    node->c = attributes;

    /* A macro has no parameter list, as a function has none: a top line of
     * its block with a type and no value is an open slot, which an
     * application fills, `@list(count: "n")`. */
    if (parserAt(parser, "(")) {
        parserFail(parser, &parser->current, "a macro has no parameter list: its open slots are lines of its block, "
                   "as in macro %s: Construct { let value: Int }", node->name);
        return node;
    }

    if (parserAt(parser, ":")) {
        parserAdvance(parser);
        int targetFlags = 0;
        RangeNode *targetGenerics = NULL;
        const char *target = parseTypeName(parser, &targetFlags, &targetGenerics);
        node->typeName = target;
        node->b = rangeNodeCreate(parser->arena, RangeNodeName, parser->path,
                                  node->line, node->column);
        ((RangeNode *)node->b)->name = target;
        node->b->generics = targetGenerics;
        ((RangeNode *)node->b)->flags = targetFlags;
        if (parserAt(parser, "->")) {
            parserAdvance(parser);
            int resultFlags = 0;
            RangeNode *resultGenerics = NULL;
            const char *result = parseTypeName(parser, &resultFlags, &resultGenerics);
            RangeNode *returns = rangeNodeCreate(parser->arena, RangeNodeName,
                                                 parser->path, node->line,
                                                 node->column);
            returns->name = result;
            returns->generics = resultGenerics;
            returns->flags = resultFlags;
            ((RangeNode *)node->b)->a = returns;
        }
    }

    if (parserAt(parser, "{")) {
        const char *around = parser->macroTarget;
        parser->macroTarget = node->typeName;
        parser->macroDepth += 1;
        parser->slotLines = 1;
        parser->macroSlots = 1;
        RangeNode *body = parseBlock(parser);
        parser->macroTarget = around;
        parser->slotLines = 0;
        parser->macroSlots = 0;
        parser->macroTop = NULL;
        parser->macroDepth -= 1;
        /* The open slots are the macro's parameters, in their order; the
         * other lines are its body. A slot's type is a type: no value of the
         * block stands for it, so nothing is left open for resolution. */
        size_t kept = 0;
        for (size_t i = 0; i < body->itemCount; ++i) {
            RangeNode *line = body->items[i];
            if (line->kind != RangeNodeParameter) { body->items[kept++] = line; continue; }
            line->flags &= ~RangeFlagOpen;
            rangeNodeAppend(parser->arena, node, line);
        }
        body->itemCount = kept;
        /* A macro C implements states its slots alone. */
        node->a = kept || !attributesContain(attributes, "builtin") ? body : NULL;
    }
    return node;
}

/* One top-level declaration. #graph blocks use the same loop and take a
 * value as well: what they hold lands in the declaration the macro is
 * applied to. Returns 0 when parsing stops. */
static int parseDeclaration(RangeParser *parser, RangeNode *owner)
{
    /* `import Math`, `import Math, Text`: the file calls each one's
     * functions by their own names. */
    if (owner->kind == RangeNodeUnit && parserAt(parser, "import") && parseImport(parser, owner))
        return !parser->failed;
    RangeNode *attributes = parseAttributes(parser);
    int word = declarationWord(parser);
    if (environmentAttribute(attributes) && word != 1) {
        parserFail(parser, &parser->current, "@environment marks a construct, as in @environment construct Spacing { let gap: Length(8) }");
        return 0;
    }
    if (word) {
        rangeNodeAppend(parser->arena, owner, parseWorded(parser, word, attributes, NULL));
    } else if (!parserAt(parser, "{") && declares(parser, 2)) {
        failBareDeclaration(parser);
        return 0;
    } else if (parserAt(parser, "macro")) {
        rangeNodeAppend(parser->arena, owner, parseMacro(parser, attributes));
    } else if (parserAt(parser, "extension")) {
        rangeNodeAppend(parser->arena, owner, parseExtension(parser, attributes));
    } else if (parserAt(parser, "{")) {
        RangeNode *emitted = parserNode(parser, RangeNodeMain);
        RangeParser start = *parser;
        emitted->a = parseBlock(parser);
        outcomeAtEnd(parser, emitted->a);
        // `Name { ... }` is a loop as a statement, but a call with a
        // trailing list when a block macro splices its target as a value.
        // Keep the expression reading for that use without changing @main.
        if (attributes && attributes->itemCount && (parser->failed ||
            (emitted->a->itemCount == 1 && emitted->a->items[0]->kind == RangeNodeWhile))) {
            parserAdvance(&start);
            // A word that starts a statement names no value: what its statement reported stands.
            static const char *const words[] = {"return", "for", "break", "continue", "let", "state", "derived", NULL};
            int statement = 0;
            for (size_t i = 0; words[i] && !statement; ++i) statement = parserAt(&start, words[i]);
            RangeNode *value = statement ? NULL : parseExpression(&start, 0);
            if (!statement && !start.failed && parserAt(&start, "}") && value && value->kind == RangeNodeCall) {
                emitted->b = value;
                if (parser->failed) {
                    emitted->a = parserNode(&start, RangeNodeBlock);
                    RangeNode *statement = parserNode(&start, RangeNodeExpressionStatement);
                    statement->a = value;
                    rangeNodeAppend(start.arena, emitted->a, statement);
                    parserAdvance(&start);
                    *parser = start;
                }
            }
        }
        emitted->c = attributes;
        rangeNodeAppend(parser->arena, owner, emitted);
    } else if (parserAtKind(parser, RangeTokenEnd)) {
        return 0;
    } else if (owner->name && strcmp(owner->name, "graph") == 0 && !parserAt(parser, "}")) {
        /* A value in #graph: a line of the declaration the macro is applied to. */
        return parseMember(parser, owner, NULL, attributes) && !parser->failed;
    } else {
        parserFail(parser, &parser->current,
                   "unexpected '%.*s' at top level",
                   (int)parser->current.length, parser->current.text);
        return 0;
    }
    return !parser->failed;
}

RangeNode *rangeParseUnit(RangeArena *arena, const char *path,
                          const char *source, size_t length,
                          char *error, size_t errorSize)
{
    RangeParser parser;
    memset(&parser, 0, sizeof(parser));
    parser.arena = arena;
    parser.path = path;
    parser.source = source;
    rangeLexerInit(&parser.lexer, path, source, 0, length, 1);
    parserAdvance(&parser);

    RangeNode *unit = rangeNodeCreate(arena, RangeNodeUnit, path, 1, 1);
    while (!parser.failed && !parserAtKind(&parser, RangeTokenEnd)) {
        if (unit->itemCount) parseLineSeparator(&parser, "declarations");
        if (!parseDeclaration(&parser, unit)) break;
    }
    if (parser.failed) {
        snprintf(error, errorSize, "%s", parser.error);
        return NULL;
    }
    error[0] = '\0';
    unit->source = rangeArenaIntern(arena, source, length);
    return unit;
}

#ifndef RANGE_SEED
/* The parts of lowering shared with the bootstrap parser. None of these
 * operations moves a lexer or requires a token stream. */
void compilerReject(RangeParser *p, long line, long column, const char *message)
{
    RangeToken at = {.line = (int)line, .column = (int)column};
    parserFail(p, &at, "%s", message);
}

long compilerLiteralPart(RangeParser *p, RangeNode *part, long from, long length)
{
    /* Copy counted bytes, including embedded zeroes. A String passed to
     * an extern would stop at the first NUL. */
    char *bytes = rangeArenaAllocate(p->arena, length + 1);
    long count = 0;
    for (long i = 0; i < length; ++i) {
        char c = p->source[from + i];
        if (c == '\\' && (++i == length || !decodeEscape(p->source[from + i], &c))) return 0;
        bytes[count++] = c;
    }
    bytes[count] = 0;
    part->flags = RangeFlagLiteral;
    part->integer = count;
    part->name = bytes;
    return 1;
}

void compilerFor(RangeParser *p, RangeNode *node, const char *name, RangeNode *sequence, RangeNode *body)
{
    lowerFor(p, node, !strcmp(name, "_") ? "for element" : rangeArenaIntern(p->arena, name, strlen(name)), sequence, body);
}

void compilerCondition(RangeParser *p, RangeNode *row)
{
    checkCondition(p, row->b, row->c, 0);
}

void compilerFixedValues(RangeParser *p, RangeNode *node) { fixedValues(p, node); }

void compilerStatement(RangeParser *p, RangeNode *node, long implicit, long outcome, long macro)
{
    RangeNode *value = node->a;
    if (outcome && !actionExpression(value)) {
        node->kind = RangeNodeReturn;
        node->line = value->line;
        node->column = value->column;
    } else if (outcome == 2) node->integer = 2;
    else {
        if (!implicit && !outcome) rejectComparisonStatement(p, value);
        if (!macro && !implicit && value)
            node->integer = plainValue(value) ? 1 : value->kind == RangeNodeCall ? 3 : 0;
    }
}

void compilerEndBody(RangeParser *p, RangeNode *owner, RangeNode *body)
{
    if (owner->kind == RangeNodeClosure) {
        for (size_t i = 0; body->itemCount > 1 && i < body->itemCount; ++i)
            if (body->items[i]->kind == RangeNodeExpressionStatement)
                rejectComparisonStatement(p, body->items[i]->a);
    } else if (owner->kind != RangeNodeMacro) outcomeAtEnd(p, body);
    int provided = owner->kind == RangeNodeMacro ? attributesContain(owner->c, "builtin")
                                               : owner->flags & (RangeFlagExtern | RangeFlagBuiltin);
    owner->a = body->itemCount || !provided ? body : NULL;
}
#endif
