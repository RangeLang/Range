#include "parser.h"
#include <errno.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static int attributesContain(const RangeNode *attributes, const char *name)
{
    for (size_t index = 0; index < attributes->itemCount; ++index) {
        if (strcmp(attributes->items[index]->name, name) == 0) return 1;
    }
    return 0;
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
