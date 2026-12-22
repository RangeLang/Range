/* C's half of Materialize.range: it holds a source's nodes and what lowering
 * still does in C, which is the loop of a `for`, the names a condition binds,
 * the function of an enum's fixed values, a block's outcome and literals.
 * Range owns the reading and calls these. The nodes live in the compilation
 * arena; no pointer into a Range string or array is retained. */
#include "compiler.h"
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- writing nodes --------------------------------------------------- */

RangeNode *compilerNode(RangeReader *reader, const char *kind, long line, long column, const char *name)
{
    RangeNodeKind k = RangeNodeUnit;
    while (k < RangeNodeKindCount && strcmp(rangeNodeKindName(k), kind)) ++k;
    if (k == RangeNodeKindCount) abort();
    RangeNode *node = rangeNodeCreate(reader->arena, k, reader->path, (int)line, (int)column);
    if (*name) node->name = rangeArenaIntern(reader->arena, name, strlen(name));
    return node;
}

void compilerLink(RangeReader *reader, RangeNode *node, const char *slot, RangeNode *child)
{
    if (!child) return;
    if (!strcmp(slot, "item")) rangeNodeAppend(reader->arena, node, child);
    else if (!strcmp(slot, "a")) node->a = child;
    else if (!strcmp(slot, "b")) node->b = child;
    else if (!strcmp(slot, "c")) node->c = child;
    else if (!strcmp(slot, "annotations")) node->annotations = child;
    else if (!strcmp(slot, "generics")) node->generics = child;
    else if (!strcmp(slot, "reference")) node->rhsReference = child;
    else abort();
}

void compilerMark(RangeNode *node, const char *mark)
{
    if (!strcmp(mark, "optional")) node->flags |= RangeFlagOptional;
    else if (!strcmp(mark, "macroType")) node->flags |= RangeFlagMacroType;
    else if (!strcmp(mark, "function")) node->flags |= RangeFlagFunction;
    else if (!strcmp(mark, "application")) node->flags |= RangeFlagApplication;
    else if (!strcmp(mark, "many")) node->flags |= RangeFlagMany;
    else if (!strcmp(mark, "binding")) node->flags |= RangeFlagBinding;
    else if (!strcmp(mark, "open")) node->flags |= RangeFlagOpen;
    else if (!strcmp(mark, "environment")) node->flags |= RangeFlagEnvironment;
    else if (!strcmp(mark, "provided")) node->environment = node->name;
    else if (!strcmp(mark, "extern")) node->flags |= RangeFlagExtern;
    else if (!strcmp(mark, "builtin")) node->flags |= RangeFlagBuiltin;
    else if (!strcmp(mark, "implicit")) node->flags |= RangeFlagImplicit;
    else if (!strcmp(mark, "default")) node->flags |= RangeFlagLiteral;
    else if (!strcmp(mark, "value")) node->flags |= RangeFlagValue;
    else if (!strcmp(mark, "read")) node->integer = RangeNameRead;
    else if (!strcmp(mark, "bind")) node->integer = RangePatternBind;
    else if (!strcmp(mark, "row")) node->integer = RangePatternRow;
    else abort();
}

void compilerOrdinal(RangeNode *node, long position) { node->integer = position; }

void compilerType(RangeReader *reader, RangeNode *node, const char *name)
{
    node->typeName = rangeArenaIntern(reader->arena, name, strlen(name));
}

void compilerExtent(RangeNode *node, long start, long end, long rhs)
{
    if (rhs) { node->rhsStart = start; node->rhsEnd = end; }
    else { node->spanStart = start; node->spanEnd = end; }
}

/* Refuses the source at a line and column; the first refusal is the one said. */
static void refuse(RangeReader *reader, int line, int column, const char *format, ...)
{
    if (reader->failed) return;
    char detail[384];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(detail, sizeof(detail), format, arguments);
    va_end(arguments);
    snprintf(reader->error, sizeof(reader->error), "%s:%d:%d: %s", reader->path, line, column, detail);
    reader->failed = 1;
}

void compilerReject(RangeReader *reader, long line, long column, const char *message)
{
    refuse(reader, (int)line, (int)column, "%s", message);
}

/* ---- literals and statements ----------------------------------------- */

static int attributesContain(const RangeNode *attributes, const char *name)
{
    for (size_t index = 0; index < attributes->itemCount; ++index) {
        if (strcmp(attributes->items[index]->name, name) == 0) return 1;
    }
    return 0;
}

/* A number as written, kept in 64 bits: 0 when it does not fit. */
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

/* A comparison computes a Bool and changes nothing, so it is not a
 * statement: its result would be unused. */
static void rejectComparisonStatement(RangeReader *reader, const RangeNode *expression)
{
    static const char *const comparisons[] = {"=", "!=", "<", ">", "<=", ">=", NULL};
    if (reader->failed || !expression || expression->kind != RangeNodeBinary) return;
    for (size_t i = 0; comparisons[i]; ++i) {
        if (strcmp(expression->name, comparisons[i]) != 0) continue;
        refuse(reader, expression->line, expression->column, "the result of this comparison is unused; related: assigning a value is written name: value");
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
static void scanCondition(RangeReader *reader, RangeNode *node, int joined, Bound *visible, Bound *made, RangeNode *bindings)
{
    if (!node || reader->failed) return;
    switch (node->kind) {
    case RangeNodeBinary:
        if (!strcmp(node->name, "&")) {
            scanCondition(reader, node->a, joined, visible, made, bindings);
            scanCondition(reader, node->b, joined, visible, made, bindings);
            return;
        }
        if (!strcmp(node->name, "=")) {
            // What a case form on the right binds, the test binds.
            scanCondition(reader, node->a, 0, visible, made, bindings);
            scanCondition(reader, node->b, joined, visible, made, bindings);
            return;
        }
        if (!strcmp(node->name, "|")) {
            Bound left = {0}, right = {0};
            size_t mark = visible->count;
            scanCondition(reader, node->a, joined, visible, &left, bindings);
            visible->count = mark;
            scanCondition(reader, node->b, joined, visible, &right, bindings);
            visible->count = mark;
            for (size_t i = 0; i < right.count && !reader->failed; ++i) {
                RangeNode *first = boundNamed(&left, right.lets[i]->name);
                if (!first) {
                    refuse(reader, right.lets[i]->line, right.lets[i]->column, "'%s' is bound on one side of '|' only; both sides bind the same names",
                                 right.lets[i]->name);
                    break;
                }
                right.lets[i]->resolvedDeclaration = first;
                bindingsRemove(bindings, right.lets[i]);
            }
            for (size_t i = 0; i < left.count && !reader->failed; ++i)
                if (!boundNamed(&right, left.lets[i]->name))
                    refuse(reader, left.lets[i]->line, left.lets[i]->column, "'%s' is bound on one side of '|' only; both sides bind the same names",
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
            refuse(reader, node->a->line, node->a->column, "'let %s' binds a name only in a case test that '&' or '|' joins into the condition",
                         node->a->name);
            return;
        }
        if (boundNamed(visible, node->a->name) || boundNamed(made, node->a->name)) {
            refuse(reader, node->a->line, node->a->column, "'%s' is bound twice in this condition", node->a->name);
            return;
        }
        boundAdd(made, node->a);
        return;
    case RangeNodeCall: {
        // A case test's arguments are patterns; what they bind is visible
        // after the test, not to the other arguments.
        scanCondition(reader, node->a, 0, visible, made, bindings);
        Bound own = {0};
        for (size_t i = 0; i < node->itemCount && !reader->failed; ++i) {
            RangeNode *value = node->items[i]->a;
            int pattern = value && (value->kind == RangeNodePattern
                || (value->kind == RangeNodeCall && value->a && (value->a->kind == RangeNodeCase
                    || (value->a->kind == RangeNodeMemberAccess && node->a && node->a->kind != RangeNodeName))));
            size_t mark = visible->count;
            for (size_t k = 0; k < own.count; ++k) boundAdd(visible, own.lets[k]);
            Bound inner = {0};
            scanCondition(reader, value, pattern && joined, visible, &inner, bindings);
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
    scanCondition(reader, node->a, 0, visible, made, bindings);
    scanCondition(reader, node->b, 0, visible, made, bindings);
    scanCondition(reader, node->c, 0, visible, made, bindings);
    for (size_t i = 0; i < node->itemCount; ++i) scanCondition(reader, node->items[i], 0, visible, made, bindings);
}

/* Checks where a condition binds; the first `earlier` bindings, a for
 * pattern's, are bound before it. */
static void checkCondition(RangeReader *reader, RangeNode *condition, RangeNode *bindings, size_t earlier)
{
    Bound visible = {0}, made = {0};
    for (size_t i = 0; i < earlier && i < bindings->itemCount; ++i) boundAdd(&visible, bindings->items[i]);
    scanCondition(reader, condition, 1, &visible, &made, bindings);
    free(visible.lets);
    free(made.lets);
}

/* A construct's body whose last line is `-> call()` gives the call's value:
 * there the conditionless branch is the outcome. */
static void outcomeAtEnd(RangeReader *reader, RangeNode *body)
{
    if (!body || !body->itemCount) return;
    RangeNode *last = body->items[body->itemCount - 1];
    if (last->kind != RangeNodeExpressionStatement || last->integer != 2) return;
    RangeNode *leave = rangeNodeCreate(reader->arena, RangeNodeReturn, last->path, last->line, last->column);
    leave->a = last->a;
    body->items[body->itemCount - 1] = leave;
}

static RangeNode *forNode(RangeReader *reader, RangeNode *at, RangeNodeKind kind, const char *name)
{
    RangeNode *node = rangeNodeCreate(reader->arena, kind, at->path, at->line, at->column);
    node->name = name ? rangeArenaIntern(reader->arena, name, strlen(name)) : NULL;
    return node;
}

static RangeNode *forArgument(RangeReader *reader, RangeNode *at, const char *label, RangeNode *value)
{
    RangeNode *argument = forNode(reader, at, RangeNodeArgument, label);
    argument->a = value;
    return argument;
}

static RangeNode *forInteger(RangeReader *reader, RangeNode *at, long long value)
{
    RangeNode *literal = forNode(reader, at, RangeNodeInteger, value ? "1" : "0");
    literal->integer = value;
    return literal;
}

/* The one switch node `for` lowers to: over `subject`, an arm for `pattern`
 * and `condition` that runs `body`, and a default the compiler writes that
 * runs `otherwise`. */
static RangeNode *forSwitch(RangeReader *reader, RangeNode *at, RangeNode *subject, RangeNode *pattern,
                            RangeNode *condition, RangeNode *body, RangeNode *otherwise)
{
    RangeNode *node = forNode(reader, at, RangeNodeSwitch, NULL);
    node->a = subject;
    RangeNode *entry = forNode(reader, at, RangeNodeSwitchCase, NULL);
    pattern->b = condition;
    entry->c = pattern->c;
    rangeNodeAppend(reader->arena, entry, pattern);
    entry->b = body;
    rangeNodeAppend(reader->arena, node, entry);
    RangeNode *rest = forNode(reader, at, RangeNodeSwitchCase, NULL);
    rest->flags |= RangeFlagLiteral | RangeFlagImplicit;
    rest->b = otherwise;
    rangeNodeAppend(reader->arena, node, rest);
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
 * <present> is the payload case of the optional the function returns. Reading knows no member
 * or case names: the call's member and label and the case's name are left
 * empty, and the type checker finds the @iteration function of the
 * sequence's type once that type is known, which takes the position as its
 * one argument, and the payload case of the optional it returns. The element
 * binding is a let, so a loop variable cannot be assigned; the position
 * advances before the body, so `continue` advances it too. */
static RangeNode *lowerFor(RangeReader *reader, RangeNode *node, const char *element,
                           RangeNode *sequence, RangeNode *body)
{
    RangeNode *loop = forNode(reader, node, RangeNodeBlock, NULL);
    RangeNode *copy = forNode(reader, node, RangeNodeLet, "for sequence");
    rangeNodeAppend(reader->arena, copy, forArgument(reader, node, NULL, sequence));
    RangeNode *index = forNode(reader, node, RangeNodeState, "for index");
    rangeNodeAppend(reader->arena, index, forArgument(reader, node, NULL, forInteger(reader, node, 0)));
    rangeNodeAppend(reader->arena, loop, copy);
    rangeNodeAppend(reader->arena, loop, index);

    RangeNode *repeat = forNode(reader, node, RangeNodeWhile, NULL);
    repeat->b = forNode(reader, node, RangeNodeBlock, NULL);

    /* The type checker finds the member by its @iteration role. */
    RangeNode *next = forNode(reader, node, RangeNodeCall, NULL);
    next->a = forNode(reader, node, RangeNodeMemberAccess, NULL);
    next->a->a = forNode(reader, node, RangeNodeName, "for sequence");
    rangeNodeAppend(reader->arena, next, forArgument(reader, node, NULL, forNode(reader, node, RangeNodeName, "for index")));

    /* <present>(let element): a case pattern without a name, which the type
     * checker resolves to the payload case of the optional the function returns. */
    RangeNode *bound = forNode(reader, node, RangeNodePattern, NULL);
    bound->integer = RangePatternCase;
    bound->flags |= RangeFlagApplication;
    bound->c = forNode(reader, node, RangeNodeBlock, "bindings");
    RangeNode *value = forNode(reader, node, RangeNodeLet, NULL);
    value->name = element;
    value->flags |= RangeFlagImplicit; /* the loop names it; no pattern writes `let` */
    rangeNodeAppend(reader->arena, bound->c, value);
    RangeNode *binding = forNode(reader, node, RangeNodePattern, NULL);
    binding->integer = RangePatternBind;
    binding->a = value;
    rangeNodeAppend(reader->arena, bound, forArgument(reader, node, NULL, binding));
    RangeNode *found = forNode(reader, node, RangeNodeBlock, NULL);
    RangeNode *end = forNode(reader, node, RangeNodeBlock, NULL);
    rangeNodeAppend(reader->arena, end, forNode(reader, node, RangeNodeBreak, NULL));
    rangeNodeAppend(reader->arena, repeat->b, forSwitch(reader, node, next, bound, NULL, found, end));

    RangeNode *step = forNode(reader, node, RangeNodeAssign, NULL);
    step->a = forNode(reader, node, RangeNodeName, "for index");
    step->b = forNode(reader, node, RangeNodeBinary, "+");
    step->b->a = forNode(reader, node, RangeNodeName, "for index");
    step->b->b = forInteger(reader, node, 1);
    rangeNodeAppend(reader->arena, found, step);

    RangeNode *run = body;
    rangeNodeAppend(reader->arena, found, run);
    rangeNodeAppend(reader->arena, loop, repeat);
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
static void fixedValues(RangeReader *reader, RangeNode *node)
{
    size_t names = 0, valued = 0;
    RangeNode *last = NULL;
    for (size_t i = 0; i < node->itemCount; ++i) {
        RangeNode *entry = node->items[i];
        if (entry->kind != RangeNodeEnumCase) continue;
        names += 1;
        if (entry->a) { valued += 1; last = entry; }
    }
    if (!valued || reader->failed) return;
    if (valued != names) {
        refuse(reader, last->line, last->column, "every name of %s has a fixed value, or none does", node->name);
        return;
    }
    RangeArena *arena = reader->arena;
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
        checkCondition(reader, row->b, row->c, 0);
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

long compilerLiteralPart(RangeReader *reader, RangeNode *part, long from, long length)
{
    /* Copy counted bytes, including embedded zeroes. A String passed to
     * an extern would stop at the first NUL. */
    char *bytes = rangeArenaAllocate(reader->arena, length + 1);
    long count = 0;
    for (long i = 0; i < length; ++i) {
        char c = reader->source[from + i];
        if (c == '\\' && (++i == length || !decodeEscape(reader->source[from + i], &c))) return 0;
        bytes[count++] = c;
    }
    bytes[count] = 0;
    part->flags = RangeFlagLiteral;
    part->integer = count;
    part->name = bytes;
    return 1;
}

void compilerFor(RangeReader *reader, RangeNode *node, const char *name, RangeNode *sequence, RangeNode *body)
{
    lowerFor(reader, node, !strcmp(name, "_") ? "for element" : rangeArenaIntern(reader->arena, name, strlen(name)), sequence, body);
}

void compilerCondition(RangeReader *reader, RangeNode *row)
{
    checkCondition(reader, row->b, row->c, 0);
}

void compilerFixedValues(RangeReader *reader, RangeNode *node) { fixedValues(reader, node); }

void compilerStatement(RangeReader *reader, RangeNode *node, long implicit, long outcome, long macro)
{
    RangeNode *value = node->a;
    if (outcome && !actionExpression(value)) {
        node->kind = RangeNodeReturn;
        node->line = value->line;
        node->column = value->column;
    } else if (outcome == 2) node->integer = 2;
    else {
        if (!implicit && !outcome) rejectComparisonStatement(reader, value);
        if (!macro && !implicit && value)
            node->integer = plainValue(value) ? 1 : value->kind == RangeNodeCall ? 3 : 0;
    }
}

void compilerEndBody(RangeReader *reader, RangeNode *owner, RangeNode *body)
{
    if (owner->kind == RangeNodeClosure) {
        for (size_t i = 0; body->itemCount > 1 && i < body->itemCount; ++i)
            if (body->items[i]->kind == RangeNodeExpressionStatement)
                rejectComparisonStatement(reader, body->items[i]->a);
    } else if (owner->kind != RangeNodeMacro) outcomeAtEnd(reader, body);
    int provided = owner->kind == RangeNodeMacro ? attributesContain(owner->c, "builtin")
                                               : owner->flags & (RangeFlagExtern | RangeFlagBuiltin);
    owner->a = body->itemCount || !provided ? body : NULL;
}
