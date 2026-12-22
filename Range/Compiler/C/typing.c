/* The type checker: specializations and what typing finds, generics,
 * closures, narrowing, patterns, layout, mutation, and written code. */
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- findings ----
 * What typing finds about a node lives beside it: in the node's own record,
 * or in the table of the specialization it was typed for, keyed by node: a
 * generic function's body for one specialization of the function, or a
 * generic construct's or enum's members, payload fields, and method bodies
 * for one specialization of the declaration. A key is
 * that specialization, or NULL for the node's own record. The table holds
 * only what typing found under the key; anything else reads the node's own. */
struct RangeFactTable { RangeNode **nodes; RangeFacts **facts; size_t capacity, count; };

static size_t factSlot(const struct RangeFactTable *table, const RangeNode *node)
{
    size_t mask = table->capacity - 1, at = ((uintptr_t)node >> 4) & mask;
    while (table->nodes[at] && table->nodes[at] != node) at = (at + 1) & mask;
    return at;
}

/* What typing found about `node` under `key`. */
RangeFacts *found(RangeNode *key, RangeNode *node)
{
    struct RangeFactTable *table = key ? key->keyed : NULL;
    if (!table) return &node->facts;
    size_t at = factSlot(table,node);
    return table->nodes[at] ? table->facts[at] : &node->facts;
}

/* ---- case tests ----
 * `.` is member access; `=` tests a case. In `phase = .failed(let reason)`
 * the right side is a form of a case, written `.name` or `Type.name`, or a
 * literal of the enum, as `true` is case true, and what the form writes
 * decides what `=` does. A bare case, or a form with `let`, `_`, or a case in
 * its arguments, is a case test: a Bool, true when
 * the subject holds that case, whose arguments are patterns for the payload
 * fields: `let x` binds one, `_` ignores it, and a case tests it in turn. A
 * form whose arguments are values is a value, compared by `=` as any other
 * is. `!=` is the negation. Inside an enum's own functions the subject may be
 * the enum's bare name, which reads the receiver. Typing records a test
 * beside the comparison as the RangeNodeCaseTest that runs in its place: a
 * the subject, b the case pattern. */

/* The form of a case an expression writes: `.name`, `Type.name` or a literal
 * such as `true`, with or without arguments. name is NULL for any other
 * expression; path is what names its type, a type written or the literal
 * itself, or NULL. */
typedef struct { const char *name; RangeNode *call, *path; } CaseForm;

static CaseForm caseForm(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *context);

/* The pattern a case form is: its arguments hold `let`, `_` and cases only,
 * which caseFormReads has checked. */
static RangeNode *casePattern(Typer *typer, SourceScope *scope, RangeNode *at, CaseForm form, RangeNode *context)
{
    RangeArena *arena = typer->report->arena;
    RangeNode *pattern = rangeNodeCreate(arena,RangeNodePattern,at->path,at->line,at->column);
    pattern->integer = RangePatternCase;
    pattern->name = form.name;
    pattern->b = form.path;
    if (!form.call) return pattern;
    pattern->flags |= RangeFlagApplication;
    for (size_t i = 0; i < form.call->itemCount; ++i) {
        RangeNode *written = form.call->items[i];
        RangeNode *argument = rangeNodeCreate(arena,RangeNodeArgument,written->path,written->line,written->column);
        argument->name = written->name;
        argument->a = written->a->kind == RangeNodePattern ? written->a
            : casePattern(typer,scope,written->a,caseForm(typer,scope,written->a,context),context);
        rangeNodeAppend(arena,pattern,argument);
    }
    return pattern;
}

/* The case test of `subject` the form is, written beside the expression at
 * `at`. */
static RangeNode *caseTest(Typer *typer, SourceScope *scope, RangeNode *at, RangeNode *subject, CaseForm form, RangeNode *context)
{
    RangeNode *test = rangeNodeCreate(typer->report->arena,RangeNodeCaseTest,at->path,at->line,at->column);
    test->a = subject;
    test->b = casePattern(typer,scope,at,form,context);
    test->name = form.name;
    return test;
}

/* The receiver a case test reads, inside an enum's own functions. */
static RangeNode *receiverSubject(RangeArena *arena, RangeNode *at)
{
    RangeNode *subject = rangeNodeCreate(arena,RangeNodeName,at->path,at->line,at->column);
    subject->flags |= RangeFlagImplicit;
    return subject;
}

/* A label row as a coverage vector of `width` columns, one per subject: a
 * row pattern's items, or the one pattern; NULL, the default, is wild. */
void patternRow(RangeNode *row, RangeNode **vector, size_t width)
{
    for (size_t k = 0; k < width; ++k) vector[k] = NULL;
    if (!row) return;
    if (row->integer != RangePatternRow) { vector[0] = row; return; }
    for (size_t k = 0; k < width && k < row->itemCount; ++k) vector[k] = row->items[k];
}

static int useful(Typer *, RangeNode ***, size_t, RangeNode **, RangeNode **, size_t, int);

/* ---- the static structure of a block of branches given as a value ----
 * A branch's condition is a Bool, but its case tests on stable subjects
 * are a pattern table: a local, a parameter, a member path of one, a
 * #target value, or the receiver, never a call or a name the branch binds.
 * The condition, read as `|` of `&`s, gives one row per alternative, with
 * one column per subject: the case test of that subject, or wild. A row
 * that also needs anything else, a guard, covers nothing for the branches
 * after it. The rows then decide which branches, and whether the last line,
 * are reached. */

static int stablePath(const RangeNode *path, const RangeNode *bindings)
{
    if (!path || path->generics) return 0;
    if (path->kind == RangeNodeName)
        return (path->flags & (RangeFlagImplicit | RangeFlagEarlier)) || !bindings || !bindingNamed(bindings,path->name);
    if (path->kind == RangeNodeEnvironment) return 1;
    return path->kind == RangeNodeMemberAccess && stablePath(path->a,bindings);
}

/* Two subjects read the same path; a narrowing is one more step of it. */
static int samePath(RangeNode *key, RangeNode *a, RangeNode *b)
{
    if (!a || !b || a->kind != b->kind || found(key,a)->narrowed != found(key,b)->narrowed) return 0;
    if ((a->flags & RangeFlagImplicit) || (b->flags & RangeFlagImplicit)) return (a->flags & RangeFlagImplicit) && (b->flags & RangeFlagImplicit);
    if (!same(a->name,b->name)) return 0;
    return a->kind != RangeNodeMemberAccess || samePath(key,a->a,b->a);
}

typedef struct { RangeNode **terms; size_t count; int guarded; } ShapeRow;
typedef struct { ShapeRow *rows; size_t count; } ShapeRows;

#define RANGE_SHAPE_ROWS 256

/* The condition as alternatives of case tests; *overflow when there are too many to check. */
static ShapeRows shapeRows(RangeArena *arena, RangeNode *key, RangeNode *node, RangeNode *bindings, int *overflow)
{
    ShapeRows out = {0};
    if (*overflow) return out;
    if (node && node->kind == RangeNodeBinary && (same(node->name,"&") || same(node->name,"|"))) {
        ShapeRows left = shapeRows(arena,key,node->a,bindings,overflow);
        ShapeRows right = shapeRows(arena,key,node->b,bindings,overflow);
        size_t count = same(node->name,"|") ? left.count + right.count : left.count * right.count;
        if (*overflow || count > RANGE_SHAPE_ROWS) { *overflow = 1; return out; }
        out.rows = rangeArenaAllocate(arena,(count ? count : 1) * sizeof(*out.rows));
        if (same(node->name,"|")) {
            memcpy(out.rows,left.rows,left.count * sizeof(*out.rows));
            memcpy(out.rows + left.count,right.rows,right.count * sizeof(*out.rows));
            out.count = count;
            return out;
        }
        for (size_t i = 0; i < left.count; ++i)
            for (size_t j = 0; j < right.count; ++j) {
                ShapeRow *row = &out.rows[out.count++];
                row->count = left.rows[i].count + right.rows[j].count;
                row->terms = rangeArenaAllocate(arena,(row->count ? row->count : 1) * sizeof(*row->terms));
                memcpy(row->terms,left.rows[i].terms,left.rows[i].count * sizeof(*row->terms));
                memcpy(row->terms + left.rows[i].count,right.rows[j].terms,right.rows[j].count * sizeof(*row->terms));
                row->guarded = left.rows[i].guarded || right.rows[j].guarded;
            }
        return out;
    }
    out.rows = rangeArenaAllocate(arena,sizeof(*out.rows));
    out.rows[0] = (ShapeRow){0};
    out.count = 1;
    RangeNode *test = node && found(key,node)->lowered ? found(key,node)->lowered : node;
    if (test && test->kind == RangeNodeCaseTest && stablePath(test->a,bindings)) {
        out.rows[0].terms = rangeArenaAllocate(arena,sizeof(*out.rows[0].terms));
        out.rows[0].terms[0] = test;
        out.rows[0].count = 1;
    } else out.rows[0].guarded = 1;
    return out;
}

/* The pattern table of a block of branches: its subjects, and one row per
 * alternative of each branch in order (the last line a wild row), each with
 * its branch and whether a guard narrows it. `overflow` marks a branch with
 * too many alternatives to check, which counts as guarded. */
typedef struct {
    RangeNode **subjects; size_t width;
    RangeNode ***rows; RangeNode **arms; int *guarded; size_t count;
} ConditionShape;

static void conditionShape(RangeArena *arena, RangeNode *key, RangeNode *node, ConditionShape *shape)
{
    size_t arms = node->itemCount;
    ShapeRows *each = rangeArenaAllocate(arena,(arms ? arms : 1) * sizeof(*each));
    size_t subjectCapacity = 1, total = 0;
    for (size_t i = 0; i < arms; ++i) {
        RangeNode *entry = node->items[i];
        int overflow = 0;
        if (entry->flags & RangeFlagLiteral || !entry->itemCount) each[i] = (ShapeRows){0};
        else each[i] = shapeRows(arena,key,entry->items[0]->b,entry->items[0]->c,&overflow);
        if (overflow) {
            each[i].rows = rangeArenaAllocate(arena,sizeof(*each[i].rows));
            each[i].rows[0] = (ShapeRow){.guarded=1};
            each[i].count = 1;
        }
        if (!each[i].count) {
            each[i].rows = rangeArenaAllocate(arena,sizeof(*each[i].rows));
            each[i].rows[0] = (ShapeRow){0};
            each[i].count = 1;
        }
        total += each[i].count;
        for (size_t r = 0; r < each[i].count; ++r) subjectCapacity += each[i].rows[r].count;
    }
    *shape = (ConditionShape){0};
    shape->subjects = rangeArenaAllocate(arena,subjectCapacity * sizeof(*shape->subjects));
    for (size_t i = 0; i < arms; ++i)
        for (size_t r = 0; r < each[i].count; ++r)
            for (size_t t = 0; t < each[i].rows[r].count; ++t) {
                RangeNode *subject = each[i].rows[r].terms[t]->a;
                size_t k = 0;
                while (k < shape->width && !samePath(key,shape->subjects[k],subject)) ++k;
                if (k < shape->width) continue;
                shape->subjects[shape->width++] = subject;
            }
    shape->rows = rangeArenaAllocate(arena,(total ? total : 1) * sizeof(*shape->rows));
    shape->arms = rangeArenaAllocate(arena,(total ? total : 1) * sizeof(*shape->arms));
    shape->guarded = rangeArenaAllocate(arena,(total ? total : 1) * sizeof(*shape->guarded));
    for (size_t i = 0; i < arms; ++i)
        for (size_t r = 0; r < each[i].count; ++r) {
            ShapeRow *row = &each[i].rows[r];
            RangeNode **vector = rangeArenaAllocate(arena,(shape->width ? shape->width : 1) * sizeof(*vector));
            for (size_t k = 0; k < shape->width; ++k) vector[k] = NULL;
            int guarded = row->guarded;
            for (size_t t = 0; t < row->count; ++t) {
                size_t k = 0;
                while (!samePath(key,shape->subjects[k],row->terms[t]->a)) ++k;
                // A second test of one subject narrows the row as a guard does.
                if (vector[k]) guarded = 1;
                else vector[k] = row->terms[t]->b;
            }
            shape->rows[shape->count] = vector;
            shape->arms[shape->count] = node->items[i];
            shape->guarded[shape->count++] = guarded;
        }
}

/* Which rows nothing before them leaves anything for: reached[i] = 0. */
static void conditionCoverage(RangeArena *arena, Typer *typer, ConditionShape *shape, RangeNode **types, int *reached)
{
    RangeNode ***rows = rangeArenaAllocate(arena,(shape->count ? shape->count : 1) * sizeof(*rows));
    size_t count = 0;
    for (size_t i = 0; i < shape->count; ++i) {
        reached[i] = useful(typer,rows,count,shape->rows[i],types,shape->width,1);
        if (!shape->guarded[i]) rows[count++] = shape->rows[i];
    }
}

/* ---- types -------------------------------------------------------------
 * A type is a specialization: a construct plus one value per generic. Equal
 * specializations are interned to one node, so type equality is identity.
 * Inside a construct's own bodies its type parameters stand for themselves;
 * its members, typed for another specialization, are found under that one.
 * Literals take the type their context requires; a construct's laws (its
 * macro applications) run once per distinct specialization and once per
 * supplied literal. Emission stays on the declaration, so those runs only
 * check. An operator calls the function its operand's type declares; the
 * literal families select the integer default and the condition type. */

/* What the typer is in the middle of. Typing one declaration from inside
 * another saves it first and restores it after, so the outer one goes on as
 * it was. */
typedef struct {
    RangeNode *function, *output, *macro, *inferred, *closureSite, *key, *deriving;
    struct OutcomePath *path;
    int loops, inferring, closures, arguments;
    size_t narrowedFloor, narrowedCount, typingCount;
} TyperContext;

static TyperContext typerSave(const Typer *typer)
{
    return (TyperContext){.function=typer->function,.output=typer->output,.macro=typer->macro,.path=typer->path,
        .inferred=typer->inferred,.closureSite=typer->closureSite,.key=typer->key,.deriving=typer->deriving,.loops=typer->loops,
        .inferring=typer->inferring,.closures=typer->closures,.arguments=typer->arguments,.narrowedFloor=typer->narrowedFloor,
        .narrowedCount=typer->narrowedCount,.typingCount=typer->typingCount};
}

static void typerRestore(Typer *typer, TyperContext saved)
{
    typer->function = saved.function; typer->output = saved.output; typer->macro = saved.macro;
    typer->path = saved.path;
    typer->inferred = saved.inferred; typer->closureSite = saved.closureSite; typer->key = saved.key; typer->loops = saved.loops;
    typer->deriving = saved.deriving;
    typer->inferring = saved.inferring; typer->closures = saved.closures; typer->arguments = saved.arguments;
    typer->narrowedFloor = saved.narrowedFloor; typer->narrowedCount = saved.narrowedCount;
    typer->typingCount = saved.typingCount;
}

/* Typing on demand starts from the top level, as typing in order does; the
 * caller restores the context returned once it is done. */
static TyperContext typerTop(Typer *typer)
{
    TyperContext saved = typerSave(typer);
    typer->function = NULL; typer->output = NULL; typer->macro = NULL; typer->inferred = NULL; typer->closureSite = NULL;
    typer->path = NULL; typer->deriving = NULL;
    typer->key = NULL; typer->loops = 0; typer->inferring = 0; typer->closures = 0; typer->arguments = 0;
    typer->narrowedFloor = typer->narrowedCount; typer->typingCount = 0;
    return saved;
}

/* The record typing writes about `node` under the typer's key, made on the
 * first write from the node's own: its resolution and type, and nothing
 * else typing finds there. */
static RangeFacts *finding(Typer *typer, RangeNode *node)
{
    RangeNode *key = typer->key;
    if (!key) return &node->facts;
    RangeArena *arena = typer->report->arena;
    struct RangeFactTable *table = key->keyed;
    if (!table) {
        table = key->keyed = rangeArenaAllocate(arena,sizeof(*table));
        *table = (struct RangeFactTable){.capacity=64};
        table->nodes = rangeArenaAllocate(arena,table->capacity * sizeof(*table->nodes));
        table->facts = rangeArenaAllocate(arena,table->capacity * sizeof(*table->facts));
        memset(table->nodes,0,table->capacity * sizeof(*table->nodes));
    }
    size_t at = factSlot(table,node);
    if (table->nodes[at]) return table->facts[at];
    if (2 * (table->count + 1) > table->capacity) {
        // Grow, keeping every record.
        struct RangeFactTable grown = {.capacity=table->capacity * 2,.count=table->count};
        grown.nodes = rangeArenaAllocate(arena,grown.capacity * sizeof(*grown.nodes));
        grown.facts = rangeArenaAllocate(arena,grown.capacity * sizeof(*grown.facts));
        memset(grown.nodes,0,grown.capacity * sizeof(*grown.nodes));
        for (size_t i = 0; i < table->capacity; ++i) {
            if (!table->nodes[i]) continue;
            size_t j = factSlot(&grown,table->nodes[i]);
            grown.nodes[j] = table->nodes[i]; grown.facts[j] = table->facts[i];
        }
        *table = grown;
        at = factSlot(table,node);
    }
    RangeFacts *facts = rangeArenaAllocate(arena,sizeof(*facts));
    *facts = (RangeFacts){.resolvedDeclaration=node->resolvedDeclaration,.type=node->type};
    table->nodes[at] = node; table->facts[at] = facts; ++table->count;
    return facts;
}

static RangeNode *typeOf(Typer *, SourceScope *, RangeNode *, RangeNode *, RangeNode *);
static RangeNode *declaredType(Typer *, SourceScope *, RangeNode *, RangeNode *);
static RangeNode *signatureType(Typer *, RangeNode *, RangeNode *, RangeNode *);
static int diverges(RangeNode *, RangeNode *);
static RangeNode *declaredTypeIn(Typer *, SourceScope *, RangeNode *, RangeNode *);
static RangeNode *lookupFunction(SourceReport *, SourceScope *, const char *);
static RangeNode *typeInitializerCall(Typer *, SourceScope *, RangeNode *, RangeNode *);
static void expectType(Typer *, RangeNode *, RangeNode *, RangeNode *, const char *);
static int admits(const RangeNode *, const RangeNode *);
static void coerce(Typer *, RangeNode *, RangeNode *, RangeNode *, const char *);

static void typeError(Typer *typer, RangeNode *at, const char *format, ...)
{
    char text[768]; va_list args; va_start(args,format);
    vsnprintf(text,sizeof(text),format,args); va_end(args);
    // Code a macro emitted is located in the macro; name the application too.
    RangeNode *emitter = typer->function ? typer->function->emittedBy : NULL;
    RangeMacroApplication *app = emitter ? emitter->macroApplication : NULL;
    size_t length = strlen(text);
    if (app && app->target && length < sizeof(text))
        snprintf(text + length,sizeof(text) - length,"; in the code @%s emits for %s at %s:%d",
                 emitter->name,app->target->name ? app->target->name : "block",app->target->path,app->target->line);
    // Code typed for one specialization of a generic declaration names it.
    RangeNode *key = typer->key;
    length = strlen(text);
    if (key && length < sizeof(text)) {
        char name[512]; describeType(name,sizeof(name),key);
        if (abstractType(key)) snprintf(text + length,sizeof(text) - length,"; in %s",name);
        else snprintf(text + length,sizeof(text) - length,"; in %s, specialized at %s:%d:%d",name,key->path,key->line,key->column);
    }
    sourceDiagnostic(typer->report,at,0,"type","%s",text);
}

static int sameLiteral(const RangeNode *, const RangeNode *);

void describeType(char *out, size_t size, const RangeNode *type)
{
    if (!type) { snprintf(out,size,"<unknown>"); return; }
    if (type->kind == RangeNodeFunctionType) {
        size_t n = (size_t)snprintf(out,size,"(");
        for (size_t i = 0; i < type->itemCount && n < size; ++i) {
            char part[160]; describeType(part,sizeof(part),type->items[i]);
            n += (size_t)snprintf(out + n,size - n,"%s%s",i ? ", " : "",part);
        }
        char result[160] = "?";
        if (type->a) describeType(result,sizeof(result),type->a);
        if (n < size) snprintf(out + n,size - n,") -> %s",result);
        return;
    }
    size_t n = (size_t)snprintf(out,size,"%s",type->name);
    RangeNode *generics = type->kind == RangeNodeSpecialization && type->values ? type->resolvedDeclaration->generics : NULL;
    if (!generics || !generics->itemCount || n >= size) return;
    n += (size_t)snprintf(out + n,size - n,"<");
    for (size_t i = 0; i < generics->itemCount && n < size; ++i) {
        RangeNode *generic = generics->items[i], *value = type->values[i];
        char inner[128];
        // Checked once, a generic stands for itself: Box<T>, Grid<width>.
        if (generic->kind == RangeNodeTypeParameter ? value && value->kind == RangeNodeSpecialization
                && faceDeclaration(value->resolvedDeclaration) && value->resolvedDeclaration->owner == generic : !value) {
            n += (size_t)snprintf(out + n,size - n,"%s%s",i ? ", " : "",generic->name);
            continue;
        }
        if (generic->kind == RangeNodeTypeParameter) describeType(inner,sizeof(inner),value);
        else {
            RangeNodeKind kind; long long integer; const char *text;
            if (!value) snprintf(inner,sizeof(inner),"?");
            else if (!lawInputs(value,&kind,&integer,&text)) snprintf(inner,sizeof(inner),"%s",value->name ? value->name : "?");
            else if (kind == RangeNodeInteger) snprintf(inner,sizeof(inner),"%lld",integer);
            else if (kind == RangeNodeCase) snprintf(inner,sizeof(inner),"%s",text);
            else snprintf(inner,sizeof(inner),"\"%s\"",text);
        }
        n += (size_t)snprintf(out + n,size - n,"%s%s: %s",i ? ", " : "",generic->name,inner);
    }
    if (n < size) snprintf(out + n,size - n,">");
}

/* Two values of one generic: the same type, or equal literals. */
static int sameGenericValue(const RangeNode *generic, RangeNode *x, RangeNode *y)
{
    if (generic->kind == RangeNodeTypeParameter) return x == y;
    return x && y ? sameLiteral(x,y) : x == y;
}

/* Whether a specialization is the one its declaration's bare name names:
 * each of its generics is a value generic holding its default, as in
 * Int<bits: 64, signed: true>, or it has none. */
int bareSpecialization(const RangeNode *specialization)
{
    RangeNode *declared = specialization->resolvedDeclaration->generics;
    for (size_t i = 0; declared && specialization->values && i < declared->itemCount; ++i) {
        RangeNode *generic = declared->items[i];
        if (generic->kind == RangeNodeTypeParameter || !sameGenericValue(generic,specialization->values[i],rangeNodeRHS(generic))) return 0;
    }
    return 1;
}

/* A specialization's values, one per generic of its declaration in order:
 * the type a type parameter names, or the value a value generic holds. */
static RangeNode **genericValues(RangeArena *arena, const RangeNode *declaration)
{
    size_t count = declaration->generics ? declaration->generics->itemCount : 0;
    if (!declaration->generics) return NULL;
    RangeNode **values = rangeArenaAllocate(arena,(count ? count : 1) * sizeof(*values));
    memset(values,0,(count ? count : 1) * sizeof(*values));
    return values;
}

/* The one specialization of a declaration for these generic values: of a
 * construct or enum, or of a generic function within `outer`, its receiver's
 * specialization, located where it is first met. */
static RangeNode *internSpecialization(Typer *typer, RangeNode *declaration, RangeNode **values, RangeNode *outer,
                                       RangeNode *at, int *created)
{
    *created = 0;
    RangeNode *list = declaration->kind == RangeNodeFunction ? typer->instances : typer->specializations;
    size_t count = values ? declaration->generics->itemCount : 0;
    for (size_t i = 0; i < list->itemCount; ++i) {
        RangeNode *candidate = list->items[i];
        if (candidate->resolvedDeclaration != declaration || candidate->outer != outer || !candidate->values != !values) continue;
        size_t matched = 0;
        while (matched < count && sameGenericValue(declaration->generics->items[matched],candidate->values[matched],values[matched])) ++matched;
        if (matched == count) return candidate;
    }
    RangeArena *arena = typer->report->arena;
    RangeNode *specialization = rangeNodeCreate(arena,RangeNodeSpecialization,at->path,at->line,at->column);
    specialization->name = declaration->name;
    specialization->resolvedDeclaration = declaration;
    specialization->values = values;
    specialization->outer = outer;
    rangeNodeAppend(arena,list,specialization);
    *created = 1;
    return specialization;
}

/* A value generic compares as written, so a float does not hold one yet. */
static int floatGeneric(Typer *typer, const RangeNode *generic, RangeNode *value)
{
    const RangeNode *literal = value && value->kind == RangeNodeUnary ? value->a : value;
    if (!literal || literal->kind != RangeNodeFloat) return 0;
    typeError(typer,value,"generic %s holds a float: a float as a value generic is not implemented",generic->name);
    return 1;
}

/* The inputs a literal gives a law: its kind and value, `-n` as one value; a
 * case its name, written `true` or `.true`. */
int lawInputs(const RangeNode *value, RangeNodeKind *kind, long long *integer, const char **text)
{
    *integer = 0; *text = NULL;
    if (value->kind == RangeNodeUnary && same(value->name,"-") && value->a && value->a->kind == RangeNodeInteger) {
        *kind = RangeNodeInteger;
        *integer = -value->a->integer;
        return value->a->integer != LLONG_MIN;
    }
    *kind = value->kind;
    if (value->kind == RangeNodeInteger) { *integer = value->integer; return 1; }
    if (value->kind == RangeNodeCase) { *text = value->name; return 1; }
    if (value->kind == RangeNodeString && value->itemCount == 1 && (value->items[0]->flags & RangeFlagLiteral)) {
        *text = value->items[0]->name;
        return 1;
    }
    return 0;
}

/* Where a specialization, or one it is nested in, holds a generic of its
 * declaration: its type or value; NULL when none holds it. */
RangeNode **genericSlot(RangeNode *specialization, RangeNode *generic)
{
    for (; specialization; specialization = specialization->outer) {
        RangeNode *declared = specialization->resolvedDeclaration->generics;
        for (size_t i = 0; declared && specialization->values && i < declared->itemCount; ++i)
            if (declared->items[i] == generic) return &specialization->values[i];
    }
    return NULL;
}

static int checkConstraint(Typer *, RangeNode *, RangeNode *, RangeNode *, RangeNode *);

/* Build the specialization named by generic arguments, in the context whose
 * type parameters the arguments may mention. */
RangeNode *specialize(Typer *typer, SourceScope *scope, RangeNode *declaration,
                      RangeNode *arguments, RangeNode *context, RangeNode *at)
{
    RangeArena *arena = typer->report->arena;
    // Values a @specializes macro shapes the declaration by select the copy
    // holding them; a copy with no generics left has one specialization.
    declaration = shapeFor(declaration,arguments);
    if (declaration->shapedFrom && !declaration->generics) return ownSpecialization(typer,declaration);
    RangeNode *declared = declaration->generics, **values = genericValues(arena,declaration);
    int isDefault = 1;
    size_t positional = 0;
    if (declared) {
        for (size_t i = 0; i < declared->itemCount; ++i) {
            RangeNode *generic = declared->items[i], *argument = NULL;
            size_t unnamed = 0;
            if (arguments) for (size_t j = 0; j < arguments->itemCount; ++j) {
                RangeNode *candidate = arguments->items[j];
                if (candidate->name ? same(candidate->name,generic->name)
                    : generic->kind == RangeNodeTypeParameter && unnamed++ == positional) { argument = candidate; break; }
            }
            if (generic->kind == RangeNodeTypeParameter && !argument && generic->b) {
                // A type parameter's default, resolved where the declaration stands.
                ++positional;
                SourceScope declarationScope = {.owner=declaration};
                RangeNode *written = generic->b;
                RangeNode *type = resolveTypeReference(typer,&declarationScope,written->name,written->generics,written->flags,NULL,written);
                if (!type) return NULL;
                checkConstraint(typer,declaration,generic,type,written);
                values[i] = type;
            } else if (generic->kind == RangeNodeTypeParameter) {
                ++positional;
                if (!argument) { typeError(typer,at,"'%s' requires generic %s",declaration->name,generic->name); return NULL; }
                RangeNode *reference = argument->a;
                if (!reference || reference->kind != RangeNodeName) { typeError(typer,argument,"generic %s requires a type",generic->name); return NULL; }
                RangeNode *type = resolveTypeReference(typer,scope,reference->name,reference->generics,reference->flags,context,reference);
                if (!type) return NULL;
                checkConstraint(typer,declaration,generic,type,argument);
                values[i] = type;
                isDefault = 0;
            } else if (argument) {
                if (floatGeneric(typer,generic,argument->a)) return NULL;
                SourceScope declarationScope = {.owner=declaration};
                RangeNode *expected = declaredTypeIn(typer,&declarationScope,generic,NULL);
                RangeNode *actual = typeOf(typer,scope,argument->a,expected,context);
                if (expected && actual && expected != actual) {
                    char want[160], got[160];
                    describeType(want,sizeof(want),expected); describeType(got,sizeof(got),actual);
                    typeError(typer,argument->a,"generic %s requires %s; found %s",generic->name,want,got);
                    return NULL;
                }
                values[i] = argument->a;
                if (!sameGenericValue(generic,values[i],rangeNodeRHS(generic))) isDefault = 0;
            } else if (generic->typeName) {
                // `<width: Int>` has no default: each use supplies it.
                typeError(typer,at,"'%s' requires generic %s",declaration->name,generic->name);
                return NULL;
            } else {
                values[i] = rangeNodeRHS(generic);
                if (floatGeneric(typer,generic,values[i])) return NULL;
            }
        }
        size_t unnamed = 0;
        if (arguments) for (size_t j = 0; j < arguments->itemCount; ++j) {
            RangeNode *candidate = arguments->items[j];
            int known = 0;
            if (!candidate->name) known = unnamed++ < positional;
            else for (size_t i = 0; i < declared->itemCount; ++i)
                if (same(candidate->name,declared->items[i]->name)) known = 1;
            if (!known && candidate->name) { typeError(typer,candidate,"'%s' has no generic named '%s'",declaration->name,candidate->name); return NULL; }
            if (!known) { typeError(typer,candidate,"'%s' takes %zu type arguments; %zu supplied",declaration->name,positional,unnamed); return NULL; }
        }
    } else if (arguments && arguments->itemCount) {
        typeError(typer,at,"'%s' takes no generic arguments",declaration->name);
        return NULL;
    }
    int created = 0;
    RangeNode *specialization = internSpecialization(typer,declaration,values,NULL,at,&created);
    if (created) {
        // The declaration's own application already covered its defaults.
        if (isDefault) specialization->found |= RangeFlagChecked;
        else queueLaws(typer,specialization,NULL,at);
    }
    return specialization;
}

/* A construct or enum without generics has one specialization, its own:
 * its bodies are typed there once, in order, in place. NULL for a generic
 * declaration: its bodies are checked once, in its own specialization of
 * faces, and typed for the specializations the program uses, each under
 * its key, as they are used. */
RangeNode *ownSpecialization(Typer *typer, RangeNode *declaration)
{
    if (declaration->generics && declaration->generics->itemCount) return NULL;
    int created = 0;
    RangeNode *specialization = internSpecialization(typer,declaration,genericValues(typer->report->arena,declaration),NULL,declaration,&created);
    specialization->found |= RangeFlagChecked;
    return specialization;
}

static int parametric(const RangeNode *);
static int graphConstruct(Typer *, const RangeNode *);

/* ---- function types ----
 * `(A, B) -> R` is a parameter's type: the parameter takes a closure, which
 * runs only while the call it is passed to runs. Function types are interned,
 * so equal ones are one node; one whose result is still being inferred, for a
 * generic call, is not interned and has no result. */
static int isFunctionType(const RangeNode *type)
{
    return type && type->kind == RangeNodeFunctionType;
}

static RangeNode *functionType(Typer *typer, RangeNode **parameters, size_t count, RangeNode *result, RangeNode *at)
{
    for (size_t i = 0; result && i < typer->functionTypes->itemCount; ++i) {
        RangeNode *candidate = typer->functionTypes->items[i];
        if (candidate->a != result || candidate->itemCount != count) continue;
        size_t matched = 0;
        while (matched < count && candidate->items[matched] == parameters[matched]) ++matched;
        if (matched == count) return candidate;
    }
    RangeArena *arena = typer->report->arena;
    RangeNode *type = rangeNodeCreate(arena,RangeNodeFunctionType,at->path,at->line,at->column);
    type->name = "->";
    for (size_t i = 0; i < count; ++i) rangeNodeAppend(arena,type,parameters[i]);
    type->a = result;
    if (result) rangeNodeAppend(arena,typer->functionTypes,type);
    return type;
}

/* A construct with no stored members, such as Void: it has one value and
 * holds nothing, so a closure that returns it yields no value, and `return`
 * needs none. The rule is structural; C names no such type. */
int unitType(Typer *typer, const RangeNode *type)
{
    if (!type || type->kind != RangeNodeSpecialization) return 0;
    RangeNode *declaration = type->resolvedDeclaration;
    if (declaration->kind != RangeNodeConstruct || graphConstruct(typer,declaration)) return 0;
    for (size_t i = 0; i < declaration->itemCount; ++i)
        if (rangeNodeDeclaresValue(declaration->items[i]->kind)) return 0;
    return 1;
}

/* ---- macro time ----
 * A macro type, @member, names a declaration of any kind that applies the
 * macro, as a grammar kind such as Let names a declaration of that kind. Its
 * values are declarations, which exist only up to macro time, and so do
 * values of grammar kinds and of types holding them, such as Array<@member>:
 * they have no runtime layout, and the evaluator compares them. A macro
 * type's specialization has the macro as its declaration.
 *
 * Some values' types depend on which declaration a reflection value holds:
 * a member kind's C-backed value, a field only some kinds of a macro type
 * declare, and what an operator or a function makes of a macro type's value.
 * Their type is known at macro time: it is accepted wherever a type is
 * expected, what is computed from it is known at macro time too, and the
 * evaluator checks it when the macro runs. */

static int isMacroType(const RangeNode *type)
{
    return type && type->kind == RangeNodeSpecialization && type->resolvedDeclaration
        && type->resolvedDeclaration->kind == RangeNodeMacro;
}

int deferredType(const Typer *typer, const RangeNode *type)
{
    return type && type == typer->deferred;
}

/* A value whose operations are chosen only at macro time: one known then, or
 * a declaration of some kind a macro type admits. */
static int macroOperand(const Typer *typer, const RangeNode *type)
{
    return deferredType(typer,type) || isMacroType(type);
}

/* Whether values of `type` exist only up to macro time. */
int macroTimeType(Typer *typer, const RangeNode *type)
{
    if (deferredType(typer,type)) return 1;
    if (!type || type->kind != RangeNodeSpecialization) return 0;
    if (isMacroType(type) || graphConstruct(typer,type->resolvedDeclaration)) return 1;
    RangeNode *declared = type->resolvedDeclaration->generics;
    for (size_t i = 0; declared && type->values && i < declared->itemCount; ++i)
        if (declared->items[i]->kind == RangeNodeTypeParameter && macroTimeType(typer,type->values[i])) return 1;
    return 0;
}

static int ordinaryValues(Typer *, const RangeNode *);
static int appliesNamed(const RangeNode *, const char *);
static RangeNode *macroValues(Typer *, RangeNode *, RangeNode *);

/* `@member` as a type: the one macro of that name. */
static RangeNode *macroTypeNamed(Typer *typer, const char *name, RangeNode *at)
{
    RangeNode *macro = NULL;
    size_t found = 0;
    RangeNodes named = rangeGraphNamed(typer->report->units,typer->report->count,name);
    for (size_t i = 0; i < named.count; ++i) {
        RangeNode *candidate = named.items[i];
        if (candidate->kind == RangeNodeMacro && !found++) macro = candidate;
    }
    if (!found) return NULL; /* undeclared is reported already */
    // Ordinary types apply the macro, declared for each kind of target they are.
    if (ordinaryValues(typer,macro)) return macroValues(typer,macro,at);
    if (found > 1) { typeError(typer,at,"'@%s' names %zu macros; a macro type names one",name,found); return NULL; }
    int created = 0;
    RangeNode *type = internSpecialization(typer,macro,NULL,NULL,macro,&created);
    if (created) {
        char spelled[160];
        snprintf(spelled,sizeof(spelled),"@%s",name);
        type->name = rangeArenaIntern(typer->report->arena,spelled,strlen(spelled));
        type->found |= RangeFlagChecked; /* the kinds it admits ran their own laws */
    }
    return type;
}

/* A value of a kind is a value of a macro type that kind applies: an Enum is
 * a @nominal. */
static int converts(const RangeNode *expected, const RangeNode *actual)
{
    return isMacroType(expected) && actual && actual->kind == RangeNodeSpecialization
        && appliesMacro(actual->resolvedDeclaration,expected->resolvedDeclaration);
}

/* ---- values of macro types ----
 * A macro that ordinary constructs and enums apply names, as a type, a value
 * of any of them: `let fruit: @fruit` holds an Apple or a Banana, and
 * Array<@fruit> holds both. Such a value is an enum the compiler writes for
 * the macro and names for it, with one case per type applying it, in the
 * order the program declares them, named for the type and holding its value
 * as its one payload field. Where a @fruit is expected, an Apple is promoted
 * to its case, as a value is to an optional's present case. `fruit = Apple`
 * tests the case, and narrows a stable value to the Apple it holds; what the
 * macro's face gives every type is read through each case. Source names no
 * case: `fruit.Apple` and `.Apple` are not Range. */

int macroUnion(const RangeNode *type)
{
    return isEnum(type) && type->resolvedDeclaration->owner && type->resolvedDeclaration->owner->kind == RangeNodeMacro;
}

/* Whether a macro's values are values of the ordinary types that apply it,
 * rather than declarations, which grammar kinds are. */
static int ordinaryValues(Typer *typer, const RangeNode *macro)
{
    int ordinary = 0;
    RangeNodes applying = rangeGraphApplying(typer->report->units,typer->report->count,macro->name);
    for (size_t i = 0; i < applying.count; ++i) {
        RangeNode *kind = applying.items[i];
        if ((kind->kind != RangeNodeConstruct && kind->kind != RangeNodeEnum) || !appliesNamed(kind,macro->name)) continue;
        if (graphConstruct(typer,kind)) return 0;
        ordinary = 1;
    }
    return ordinary;
}

/* The enum a macro's values are, written on first use and owned by the
 * first macro of that name; its overloads for other kinds of target share it. */
static RangeNode *macroValues(Typer *typer, RangeNode *macro, RangeNode *at)
{
    RangeNode *values = NULL;
    for (size_t i = 0; i < typer->unions->itemCount && !values; ++i)
        if (typer->unions->items[i]->owner == macro) values = typer->unions->items[i];
    RangeArena *arena = typer->report->arena;
    if (!values) {
        values = rangeNodeCreate(arena,RangeNodeEnum,macro->path,macro->line,macro->column);
        char spelled[160];
        snprintf(spelled,sizeof(spelled),"@%s",macro->name);
        values->name = rangeArenaIntern(arena,spelled,strlen(spelled));
        values->owner = macro;
        rangeNodeAppend(arena,typer->unions,values);
        long long ordinal = 0;
        RangeNodes applying = rangeGraphApplying(typer->report->units,typer->report->count,macro->name);
        for (size_t i = 0; i < applying.count; ++i) {
            RangeNode *kind = applying.items[i];
            if ((kind->kind != RangeNodeConstruct && kind->kind != RangeNodeEnum) || !appliesNamed(kind,macro->name)) continue;
            // ownSpecialization cannot describe a value generic either.
            if (kind->generics && kind->generics->itemCount) {
                typeError(typer,at,"values of @%s are not implemented for generic types: %s applies @%s, so a @%s value "
                          "would hold any specialization of it",macro->name,kind->name,macro->name,macro->name);
                continue;
            }
            RangeNode *entry = rangeNodeCreate(arena,RangeNodeEnumCase,kind->path,kind->line,kind->column);
            entry->name = kind->name;
            entry->integer = ordinal++;
            RangeNode *field = rangeNodeCreate(arena,RangeNodeLet,kind->path,kind->line,kind->column);
            field->name = "0";
            field->typeName = kind->name;
            RangeFacts *facts = found(NULL,field);
            facts->type = ownSpecialization(typer,kind);
            facts->found |= RangeFlagTyped;
            rangeNodeAppend(arena,entry,field);
            rangeNodeAppend(arena,values,entry);
        }
    }
    int created = 0;
    RangeNode *type = internSpecialization(typer,values,NULL,NULL,at,&created);
    if (created) type->found |= RangeFlagChecked; /* the types it holds ran their own laws */
    return type;
}

/* The case of `type`, an optional or a macro's values, that holds a value of
 * `actual`: what such a value is promoted to where `type` is expected. */
RangeNode *wrappingCase(Typer *typer, RangeNode *type, RangeNode *actual)
{
    RangeNode *present = NULL, *wrapped = optionalWrapped(typer,type,&present);
    // A concrete value in an optional macro slot first takes its macro case.
    if (wrapped) return wrapped == actual || converts(wrapped,actual)
        || (macroUnion(wrapped) && wrappingCase(typer,wrapped,actual)) ? present : NULL;
    if (!macroUnion(type) || !actual || actual->kind != RangeNodeSpecialization) return NULL;
    RangeNode *entry = enumCase(type->resolvedDeclaration,actual->resolvedDeclaration->name);
    return entry && memberTypeIn(typer,type,entry->items[0]) == actual ? entry : NULL;
}

/* The type holding a value of `a` and one of `b`, two different types: the
 * one that wraps the other in a case, else the values of the one macro both
 * apply, as a Stack and a Text are both a @view. NULL when nothing holds
 * both. */
static RangeNode *holdingBoth(Typer *typer, RangeNode *a, RangeNode *b, RangeNode *at)
{
    if (!a || !b || a == b) return a ? a : b;
    if (wrappingCase(typer,a,b)) return a;
    if (wrappingCase(typer,b,a)) return b;
    if (a->kind != RangeNodeSpecialization || b->kind != RangeNodeSpecialization) return NULL;
    const RangeNode *first = a->resolvedDeclaration, *second = b->resolvedDeclaration;
    RangeNode *shared = NULL;
    for (size_t i = 0; first && first->c && i < first->c->itemCount; ++i) {
        RangeNode *macro = first->c->items[i]->resolvedDeclaration;
        if (!macro || macro->kind != RangeNodeMacro || !appliesNamed(second,macro->name) || !ordinaryValues(typer,macro)) continue;
        if (shared && !same(shared->name,macro->name)) return NULL; /* two macros hold both: neither is chosen */
        if (!shared) shared = macro;
    }
    RangeNode *values = shared ? macroValues(typer,shared,at) : NULL;
    return values && wrappingCase(typer,values,a) && wrappingCase(typer,values,b) ? values : NULL;
}

RangeNode *resolveTypeReference(Typer *typer, SourceScope *scope, const char *name,
                                RangeNode *generics, int flags, RangeNode *context, RangeNode *at)
{
    if (!name || !*name) return NULL;
    if (flags & RangeFlagFunction) {
        // Each part resolves where the written type stands. A result that
        // does not resolve yet, an unbound type parameter, is inferred.
        if (!generics) return NULL;
        RangeNode **parts = rangeArenaAllocate(typer->report->arena,(generics->itemCount ? generics->itemCount : 1) * sizeof(*parts));
        for (size_t i = 0; i < generics->itemCount; ++i) {
            RangeNode *written = generics->items[i]->a;
            parts[i] = resolveTypeReference(typer,scope,written->name,written->generics,written->flags,context,written);
            if (!parts[i]) return NULL;
        }
        RangeNode *written = generics->a;
        RangeNode *result = written ? resolveTypeReference(typer,scope,written->name,written->generics,written->flags,context,written) : NULL;
        return functionType(typer,parts,generics->itemCount,result,at);
    }
    if (flags & RangeFlagOptional) {
        // `T?` is the construct applying @optional, specialized with T.
        RangeNode *optional = NULL;
        size_t found = 0;
        RangeNodes applying = rangeGraphApplying(typer->report->units,typer->report->count,builtinName(BuiltinOptional));
        for (size_t i = 0; i < applying.count; ++i) {
            RangeNode *candidate = applying.items[i];
            if ((candidate->kind == RangeNodeConstruct || candidate->kind == RangeNodeEnum)
                && appliesBuiltin(candidate,BuiltinOptional)) { optional = candidate; ++found; }
        }
        if (found != 1) {
            sourceDiagnostic(typer->report,at,0,"undeclared","'%s?' needs exactly one construct applying @optional; found %zu",name,found);
            return NULL;
        }
        RangeArena *arena = typer->report->arena;
        RangeNode *wrapped = rangeNodeCreate(arena,RangeNodeName,at->path,at->line,at->column);
        wrapped->name = name; wrapped->generics = generics; wrapped->flags = flags & ~RangeFlagOptional;
        RangeNode *arguments = rangeNodeCreate(arena,RangeNodeBlock,at->path,at->line,at->column);
        arguments->name = "genericArguments";
        RangeNode *argument = rangeNodeCreate(arena,RangeNodeArgument,at->path,at->line,at->column);
        argument->a = wrapped;
        rangeNodeAppend(arena,arguments,argument);
        return specialize(typer,scope,optional,arguments,context,at);
    }
    if (flags & RangeFlagMacroType) return macroTypeNamed(typer,name,at);
    RangeNode *declared = context && context->kind == RangeNodeSpecialization && context->values ? context->resolvedDeclaration->generics : NULL;
    for (size_t i = 0; declared && i < declared->itemCount; ++i)
        if (declared->items[i]->kind == RangeNodeTypeParameter && same(declared->items[i]->name,name)) return context->values[i];
    RangeNode *declaration = dottedLookup(typer->report,scope,name,2);
    // A generic function's type parameter names the type its specialization binds.
    RangeNode **slot = declaration && declaration->kind == RangeNodeTypeParameter && !generics ? genericSlot(typer->key,declaration) : NULL;
    if (slot && *slot) return *slot;
    if (!declaration || (declaration->kind != RangeNodeConstruct && declaration->kind != RangeNodeEnum))
        return NULL; /* undeclared is reported already */
    // As in Swift, a generic declaration's bare name inside its own bodies is
    // the specialization being typed: `Optional` in Optional<Wrapped>'s methods.
    // Value generics too: `#target.name` in Int's operators is Int<bits: 8> there.
    if (!generics && context && context->kind == RangeNodeSpecialization
        && (context->resolvedDeclaration == declaration || context->resolvedDeclaration->shapedFrom == declaration)
        && declaration->generics) return context;
    return specialize(typer,scope,declaration,generics,context,at);
}

static int optionalWithoutValue(const RangeNode *);

/* The optional's case without a payload, a value written beside `at`: what
 * `let v: T?` starts as. */
static RangeNode *absentValue(Typer *typer, RangeNode *at, RangeNode *type)
{
    if (!optionalWrapped(typer,type,NULL)) return NULL;
    RangeNode *declaration = type->resolvedDeclaration;
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *entry = declaration->items[i];
        if (entry->kind != RangeNodeEnumCase || entry->itemCount) continue;
        RangeNode *value = rangeNodeCreate(typer->report->arena,RangeNodeCase,at->path,at->line,at->column);
        value->name = entry->name;
        value->resolvedDeclaration = entry;
        value->type = type;
        return value;
    }
    return NULL;
}

static RangeNode *declaredType(Typer *typer, SourceScope *scope, RangeNode *node, RangeNode *context)
{
    if (node->kind == RangeNodeParameter)
        return node->b ? resolveTypeReference(typer,scope,node->b->name,node->b->generics,node->flags,context,node->b) : NULL;
    if (node->flags & RangeFlagMany) return NULL; /* @many storage is not a standalone value */
    RangeFacts *facts = found(typer->key,node);
    if (facts->lowered && facts->lowered->kind == RangeNodeCall) return found(typer->key,facts->lowered)->type; /* `let r: step(x: 1)` */
    if (node->typeName && (node->flags & RangeFlagApplication) && facts->type) return facts->type; /* construction */
    // `derived body: Stack<axis: .x>(gap: 8.0)` read before its own line is typed: the call it is there.
    if (node->kind == RangeNodeDerived && node->typeName && (node->flags & RangeFlagApplication)
        && (lookupFunction(typer->report,scope,node->typeName) || importedFunction(typer->report,node->path,node->typeName)))
        return typeInitializerCall(typer,scope,node,context);
    // A bare name's resolved declaration decides its meaning: a value is
    // copied, a construct is a requirement.
    if (node->typeName && node->rhsReference && !node->generics) {
        RangeNode *value = sourceLookup(typer->report,scope,node->typeName,0);
        if (value && (rangeNodeDeclaresValue(value->kind) || value->kind == RangeNodeParameter) && value != node) {
            finding(typer,node->rhsReference)->resolvedDeclaration = value;
            return typeOf(typer,scope,node->rhsReference,NULL,context);
        }
    }
    if (node->typeName) {
        RangeNode *type = resolveTypeReference(typer,scope,node->typeName,node->generics,node->flags,context,node);
        // An enum's lets are its cases' payload fields: types, not bindings.
        if (optionalWithoutValue(node) && !(scope && scope->owner && scope->owner->kind == RangeNodeEnum))
            finding(typer,node)->lowered = absentValue(typer,node,type);
        return type;
    }
    // `let inner: Outer.Inner` requires the nested type its path names.
    if ((facts->found & RangeFlagRequired) || requiredPath(typer->report,scope,node)) {
        finding(typer,node)->found |= RangeFlagRequired;
        return resolveTypeReference(typer,scope,typePathText(typer->report,node->items[0]->a),NULL,node->flags,context,node);
    }
    // A literal member of the construct its literal selects (Int's `value: 0`)
    // has that construct's own specialization.
    RangeNode *rhs = rangeNodeRHS(node);
    return rhs ? typeOf(typer,scope,rhs,context,context) : NULL;
}

/* The key a declaration's members, payload fields, and methods are typed
 * under for `type`, a specialization of it: that specialization when the
 * declaration is generic; NULL for one that is not, typed in place. */
RangeNode *keyOf(const RangeNode *declaration, RangeNode *type)
{
    return declaration && declaration->generics && declaration->generics->itemCount && type
        && type->kind == RangeNodeSpecialization && type->resolvedDeclaration == declaration ? type : NULL;
}

static int memberOf(const RangeNode *, const RangeNode *);

/* The declared type of a generic, member, or parameter, for `context`: a
 * member of context's declaration is typed under its key, whatever key the
 * code that asks is typed under, so each specialization keeps its own
 * findings about the declaration's nodes. */
static RangeNode *declaredTypeIn(Typer *typer, SourceScope *scope, RangeNode *node, RangeNode *context)
{
    RangeNode *key = typer->key;
    typer->key = context && memberOf(context->resolvedDeclaration,node) ? keyOf(context->resolvedDeclaration,context) : NULL;
    RangeNode *type = declaredType(typer,scope,node,context);
    typer->key = key;
    return type;
}

static void typeMember(Typer *, SourceScope *, RangeNode *, RangeNode *);
static SourceScope *enclosingScope(Typer *, RangeNode *, SourceScope[33]);

/* A member's or payload field's type in `type`, a specialization of its
 * declaration: typed under that specialization's key, from the top level,
 * the first time it is asked for, wherever that is. */
RangeNode *memberTypeIn(Typer *typer, RangeNode *type, RangeNode *member)
{
    RangeNode *declaration = type->resolvedDeclaration, *key = keyOf(declaration,type);
    if (!(found(key,member)->found & RangeFlagTyped)) {
        SourceScope scopes[33], scope = {.owner=declaration,.parent=enclosingScope(typer,declaration,scopes)};
        TyperContext outer = typerTop(typer);
        typer->key = key;
        typeMember(typer,&scope,member,type);
        typerRestore(typer,outer);
    }
    return found(key,member)->type;
}

RangeNode *findMember(RangeNode *declaration, const char *name)
{
    for (size_t i = 0; i < declaration->itemCount; ++i)
        if (rangeNodeDeclaresValue(declaration->items[i]->kind) && same(declaration->items[i]->name,name))
            return declaration->items[i];
    return NULL;
}

static RangeNode *findFunction(RangeNode *owner, const char *name)
{
    for (size_t i = 0; i < owner->itemCount; ++i)
        if (owner->items[i]->kind == RangeNodeFunction && same(owner->items[i]->name,name)) return owner->items[i];
    return NULL;
}

/* A member's type in a specialization of its declaration. A grammar kind's
 * builtin member without a type, such as Let's value, is C's reflection of
 * the declaration, known at macro time. */
RangeNode *memberType(Typer *typer, RangeNode *declaration, RangeNode *member, RangeNode *receiver)
{
    if (builtinMember(member) && !member->typeName && graphConstruct(typer,declaration)) return typer->deferred;
    return memberTypeIn(typer,receiver,member);
}

/* The kinds a macro type admits: the constructs and enums applying its macro. */
static size_t macroKinds(Typer *typer, const RangeNode *type, RangeNode **kinds, size_t capacity)
{
    size_t count = 0;
    RangeNodes applying = rangeGraphApplying(typer->report->units,typer->report->count,type->resolvedDeclaration->name);
    for (size_t i = 0; i < applying.count; ++i) {
        RangeNode *kind = applying.items[i];
        if ((kind->kind == RangeNodeConstruct || kind->kind == RangeNodeEnum)
            && appliesMacro(kind,type->resolvedDeclaration) && count < capacity) kinds[count++] = kind;
    }
    return count;
}

/* `member.name` on a value of a macro type: the type every kind admitted
 * gives the field, when all declare it with one type. A field only some
 * kinds declare, or declare with different types, is known at macro time,
 * from the declaration the value holds. */
static RangeNode *macroTypeMember(Typer *typer, RangeNode *type, const char *name, RangeNode *at)
{
    RangeNode *kinds[32], *found = NULL;
    size_t count = macroKinds(typer,type,kinds,32), declaring = 0;
    int agree = 1, function = 0;
    for (size_t i = 0; i < count; ++i) {
        RangeNode *member = findMember(kinds[i],name);
        if (!member) { function |= findFunction(kinds[i],name) != NULL; continue; }
        if (member->flags & RangeFlagMany) { typeError(typer,at,"'%s' holds @many storage and is not a value",name); return NULL; }
        // A generic kind's field has a type only per specialization.
        RangeNode *own = ownSpecialization(typer,kinds[i]);
        RangeNode *field = own ? memberType(typer,kinds[i],member,own) : typer->deferred;
        if (!declaring++) found = field;
        else if (field != found) agree = 0;
    }
    if (!count) return NULL; /* no kind applies the macro: nothing says what its values hold */
    if (!declaring) {
        char t[160]; describeType(t,sizeof(t),type);
        if (function) typeError(typer,at,"'%s.%s' is a function; call it",t,name);
        else typeError(typer,at,"%s has no member '%s'",t,name);
        return NULL;
    }
    return declaring == count && agree && found ? found : typer->deferred;
}

/* ---- enums ----
 * An enum is a closed union: a value is one of its cases, and a case may carry
 * payload fields. A case's fields are Let nodes named by label, or by position
 * when unlabeled. The case's ordinal is its tag. */

int isEnum(const RangeNode *type)
{
    return type && type->kind == RangeNodeSpecialization && type->resolvedDeclaration
        && type->resolvedDeclaration->kind == RangeNodeEnum;
}

RangeNode *enumCase(const RangeNode *declaration, const char *name)
{
    for (size_t i = 0; declaration && name && i < declaration->itemCount; ++i)
        if (declaration->items[i]->kind == RangeNodeEnumCase && same(declaration->items[i]->name,name))
            return declaration->items[i];
    return NULL;
}

static int enumPayloads(const RangeNode *declaration)
{
    for (size_t i = 0; i < declaration->itemCount; ++i)
        if (declaration->items[i]->kind == RangeNodeEnumCase && declaration->items[i]->itemCount) return 1;
    return 0;
}

static int labeledField(const RangeNode *field)
{
    return field->name && !(field->name[0] >= '0' && field->name[0] <= '9');
}

static int parametric(const RangeNode *declaration)
{
    for (size_t i = 0; declaration->generics && i < declaration->generics->itemCount; ++i)
        if (declaration->generics->items[i]->kind == RangeNodeTypeParameter) return 1;
    return 0;
}

/* A word a literal rule selected: the case node that holds the enum it names. */
int literalWord(const RangeNode *node)
{
    return node && node->kind == RangeNodeCase && node->resolvedType;
}

/* The macro whose literal rule selects `declaration`. */
RangeNode *literalRule(const RangeNode *declaration)
{
    for (size_t i = 0; declaration && declaration->c && i < declaration->c->itemCount; ++i) {
        RangeNode *macro = declaration->c->items[i]->resolvedDeclaration;
        if (macro && macro->literalDefault == declaration) return macro;
    }
    return NULL;
}

/* A literal of an enum is the case with the same text: of the enum its rule
 * selects, or of the one expected, if that one applies the same macro. */
static RangeNode *literalEnum(Typer *typer, RangeNode *literal, RangeNode *expected)
{
    RangeNode *wrapped = optionalWrapped(typer,expected,NULL), *held = wrapped ? wrapped : expected;
    if (isEnum(held) && appliesMacro(held->resolvedDeclaration,literalRule(literal->resolvedType))) return held;
    return specialize(typer,NULL,literal->resolvedType,NULL,NULL,literal);
}

/* The enum a `.case` names: the one its context expects. A literal names its own. */
static RangeNode *contextualEnum(Typer *typer, RangeNode *at, RangeNode *expected)
{
    if (literalWord(at)) return literalEnum(typer,at,expected);
    if (isEnum(expected)) return expected;
    if (expected) {
        char want[160]; describeType(want,sizeof(want),expected);
        typeError(typer,at,"'.%s' names an enum case, but the context expects %s",at->name,want);
    } else typeError(typer,at,"'.%s' needs a context that names its enum",at->name);
    return NULL;
}

/* `Light.red`: the enum written in the path, specialized by its context when
 * the path supplies no generic arguments. */
static RangeNode *pathEnum(Typer *typer, SourceScope *scope, RangeNode *declaration, RangeNode *path,
                           RangeNode *expected, RangeNode *context, RangeNode *at)
{
    if (path->generics) return specialize(typer,scope,declaration,path->generics,context,at);
    if (expected && expected->kind == RangeNodeSpecialization && expected->resolvedDeclaration == declaration) return expected;
    if (context && context->resolvedDeclaration == declaration) return context;
    if (!parametric(declaration)) return specialize(typer,scope,declaration,NULL,context,at);
    typeError(typer,at,"'%s' needs its generic arguments here; the context does not supply them",declaration->name);
    return NULL;
}

/* `Int?` written before `.case`, as in `Int?.absent`: the optional of the
 * type, the enum applying @optional specialized with it. */
static RangeNode *optionalPath(Typer *typer, SourceScope *scope, RangeNode *path, RangeNode *context)
{
    if (!path || path->kind != RangeNodeName || !(path->flags & RangeFlagOptional)) return NULL;
    RangeNode *type = resolveTypeReference(typer,scope,path->name,path->generics,RangeFlagOptional,context,path);
    return isEnum(type) ? type : NULL;
}

static RangeNode *namedCase(Typer *typer, RangeNode *type, const char *name, RangeNode *at)
{
    if (macroUnion(type) && !(at->flags & RangeFlagImplicit)) {
        typeError(typer,at,"%s has no cases; related: '%s = %s' tests whether a %s value holds %s",
                  type->name,"value",name,type->name,name);
        return NULL;
    }
    RangeNode *found = enumCase(type->resolvedDeclaration,name);
    if (!found) { char t[160]; describeType(t,sizeof(t),type); typeError(typer,at,"%s has no case '%s'",t,name); }
    return found;
}

/* Specialize a one-parameter collection and check the call that lowering
 * will make. A generic parameter alone doesn't guarantee that the method
 * actually accepts that parameter. */
static RangeNode *collectionOf(Typer *typer, RangeNode *collection, RangeNode *element, RangeNode *at, RangeNode **append)
{
    if (!collection || collection->kind != RangeNodeConstruct || !collection->generics
        || collection->generics->itemCount != 1 || collection->generics->items[0]->kind != RangeNodeTypeParameter) return NULL;
    size_t count = 0;
    *append = insertionFunction(collection,&count);
    if (!*append || count != 1 || (*append)->itemCount != 1) return NULL;
    RangeNode **values = genericValues(typer->report->arena,collection);
    values[0] = element;
    int created = 0;
    RangeNode *list = internSpecialization(typer,collection,values,NULL,at,&created);
    if (created) queueLaws(typer,list,NULL,at);
    return signatureType(typer,*append,(*append)->items[0],list) == element ? list : NULL;
}

/* `Direction.names`: every value of a declaration of names, in written
 * order, as an Array of it: north, south, east. A case named `names` is
 * that case instead. The list is known before run; the evaluator builds it
 * with Array's @insertion function, which is typed here for this
 * specialization. */
static RangeNode *typeNames(Typer *typer, RangeNode *access, RangeNode *type)
{
    RangeNode *declaration = type->resolvedDeclaration;
    const char *written = typePathText(typer->report,access->a);
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *entry = declaration->items[i];
        if (entry->kind != RangeNodeEnumCase || !entry->itemCount) continue;
        typeError(typer,access,"%s%s.names lists a declaration's names, and '%s' carries a value",
                  written,access->a->flags & RangeFlagOptional ? "?" : "",entry->name);
        return NULL;
    }
    // The reflection API promises Array independently of literal syntax.
    RangeNode *array = sourceLookup(typer->report,NULL,"Array",2);
    RangeNode *append = NULL, *list = collectionOf(typer,array,type,access,&append);
    if (!list) {
        typeError(typer,access,"%s.names is an Array<%s>, and no Array<Element> with one @insertion function is declared in the loaded sources",
                  written,written);
        return NULL;
    }
    (void)typeOnDemand(typer,append,list);
    finding(typer,access)->resolvedDeclaration = declaration;
    return list;
}

/* `.value(number: 7)`: one argument per payload field, in order, labeled as
 * the field is. */
static void typePayload(Typer *typer, SourceScope *scope, RangeNode *at, RangeNode *type, RangeNode *entry,
                        RangeNode **arguments, size_t count, RangeNode *context)
{
    char t[160]; describeType(t,sizeof(t),type);
    if (count != entry->itemCount)
        typeError(typer,at,"case '%s' of %s takes %zu payload fields; %zu supplied",entry->name,t,entry->itemCount,count);
    for (size_t i = 0; i < count && i < entry->itemCount; ++i) {
        RangeNode *argument = arguments[i], *field = entry->items[i];
        if (labeledField(field) && !same(argument->name,field->name) && (i || argument->name))
            typeError(typer,argument,"payload field %zu of '%s' requires label '%s'",i + 1,entry->name,field->name);
        else if (!labeledField(field) && argument->name)
            typeError(typer,argument,"payload field %zu of '%s' takes no label",i + 1,entry->name);
        finding(typer,argument)->resolvedDeclaration = field;
        listMeaning(typer->report,argument,argument->name,field);
        RangeNode *expected = memberTypeIn(typer,type,field);
        char what[200]; snprintf(what,sizeof(what),"payload field %zu of '%s'",i + 1,entry->name);
        coerce(typer,argument->a,expected,typeOf(typer,scope,argument->a,expected,context),what);
    }
}

static int isLiteral(const RangeNode *node)
{
    return node->kind == RangeNodeInteger || node->kind == RangeNodeFloat || node->kind == RangeNodeString || literalWord(node);
}

/* Operands typed from the other side: literals and `.case` forms. */
static int contextual(const RangeNode *node)
{
    return node && (isLiteral(node) || node->kind == RangeNodeCase
        || (node->kind == RangeNodeCall && node->a && node->a->kind == RangeNodeCase));
}

int bytesType(const RangeNode *type)
{
    return type && type->kind == RangeNodeSpecialization && bytesDeclaration(type->resolvedDeclaration);
}

/* A function named by an operator symbol rather than a name. */
int operatorName(const char *name)
{
    return name && *name && !isalpha((unsigned char)*name) && *name != '_';
}

/* `&` and `|` evaluate their right operand only when the left does not
 * decide the result: their builtin functions are C control flow. */
int shortCircuit(const RangeNode *function)
{
    return function && (function->flags & RangeFlagBuiltin) && (same(function->name,"&") || same(function->name,"|"));
}

/* `=` on values of `type` is checked once every type is known: layouts and
 * member types are complete then. */
static void noteEquality(Typer *typer, RangeNode *type, RangeNode *at)
{
    if (macroTimeType(typer,type)) {
        // Values that exist only up to macro time hold declarations.
        sourceDiagnostic(typer->report,at,1,"C-implementation","'=' here compares values that exist only up to macro time, in C: declarations by their identity");
        return;
    }
    // A generic body typed for several specializations compares one type there once.
    for (size_t i = 0; i < typer->equalityCount; ++i)
        if (typer->equalities[i].type == type && typer->equalities[i].at == at) return;
    if (typer->equalityCount == typer->equalityCapacity) {
        typer->equalityCapacity = typer->equalityCapacity ? typer->equalityCapacity * 2 : 64;
        void *grown = rangeArenaAllocate(typer->report->arena,typer->equalityCapacity * sizeof(*typer->equalities));
        if (typer->equalityCount) memcpy(grown,typer->equalities,typer->equalityCount * sizeof(*typer->equalities));
        typer->equalities = grown;
    }
    typer->equalities[typer->equalityCount].type = type;
    typer->equalities[typer->equalityCount].key = typer->key;
    typer->equalities[typer->equalityCount++].at = at;
}

static void expectType(Typer *typer, RangeNode *at, RangeNode *expected, RangeNode *actual, const char *what)
{
    if (!expected || !actual || expected == actual || deferredType(typer,expected) || deferredType(typer,actual)
        || converts(expected,actual)) return;
    char want[160], got[160];
    describeType(want,sizeof(want),expected); describeType(got,sizeof(got),actual);
    typeError(typer,at,"%s requires %s; found %s",what,want,got);
}

/* `T?` is the enum applying @optional: its single payload case and, in this
 * specialization, the type that case wraps. */
RangeNode *optionalWrapped(Typer *typer, RangeNode *type, RangeNode **present)
{
    if (!isEnum(type) || !appliesBuiltin(type->resolvedDeclaration,BuiltinOptional)) return NULL;
    RangeNode *declaration = type->resolvedDeclaration, *payload = NULL;
    size_t payloads = 0;
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *entry = declaration->items[i];
        if (entry->kind != RangeNodeEnumCase || !entry->itemCount) continue;
        payloads += entry->itemCount == 1 ? 1 : 2;
        payload = entry;
    }
    if (payloads != 1) return NULL;
    if (present) *present = payload;
    return memberTypeIn(typer,type,payload->items[0]);
}

/* Optional promotion, as in Swift: where `T?` is expected, a value of T is the
 * present case holding it; where a macro's values are expected, an Apple is
 * the case holding it. The type promoted to is recorded beside the
 * expression, whose type stays T. */
/* Whether a block returns a value anywhere. */
static int returnsValue(const RangeNode *node)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeClosure) return 0;
    if (node->kind == RangeNodeReturn && node->a) return 1;
    if (returnsValue(node->a) || returnsValue(node->b) || returnsValue(node->c)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (returnsValue(node->items[i])) return 1;
    return 0;
}

/* `one(n: log())` where log returns nothing: reported, as `what` needs a
 * value, of `expected` when that is known. How the function is written
 * says so, so a result not decided yet, or one whose body has errors, is
 * not mistaken for none. A call that never returns needs no value. */
static int givesNothing(Typer *typer, RangeNode *value, RangeNode *expected, const char *what)
{
    if (!value || value->kind != RangeNodeCall || !value->a || (expected && unitType(typer,expected))) return 0;
    RangeNode *callee = found(typer->key,value->a)->resolvedDeclaration;
    if (!callee || callee->kind != RangeNodeFunction || callee->b || returnsValue(callee->a) || diverges(typer->key,value)) return 0;
    char t[160]; describeType(t,sizeof(t),expected);
    if (expected) typeError(typer,value->a,"%s requires %s; '%s' gives no value",what,t,callee->name);
    else typeError(typer,value->a,"%s needs a value; '%s' gives none",what,callee->name);
    return 1;
}

/* Whether a value of type `actual` is taken where `expected` is wanted: the
 * one rule, asked by what reports a mismatch and by what chooses among
 * functions. 0: it is not. 1: as it is. 2: wrapped in the case of
 * `expected` that holds it, as a T is where `T?` is wanted. */
static int accepts(Typer *typer, RangeNode *expected, RangeNode *actual)
{
    if (!expected || !actual || expected == actual || deferredType(typer,expected) || deferredType(typer,actual)
        || converts(expected,actual)) return 1;
    // While checking a generic body its constraint proves membership.
    // The specialization records the concrete case once the type is known.
    if (actual->kind == RangeNodeSpecialization && faceDeclaration(actual->resolvedDeclaration)) {
        RangeNode *held = optionalWrapped(typer,expected,NULL);
        if (!held) held = expected;
        if (macroUnion(held)) {
            RangeNode constraint = {.kind = RangeNodeName, .flags = RangeFlagMacroType, .name = held->resolvedDeclaration->owner->name};
            if (admits(&constraint,actual)) return 1;
        }
    }
    return wrappingCase(typer,expected,actual) ? 2 : 0;
}

static void coerce(Typer *typer, RangeNode *expr, RangeNode *expected, RangeNode *actual, const char *what)
{
    if (expr) finding(typer,expr)->promoted = NULL; /* typing records it afresh */
    if (!actual && givesNothing(typer,expr,expected,what)) return;
    int taken = accepts(typer,expected,actual);
    if (taken == 2 && expr) finding(typer,expr)->promoted = expected;
    if (taken == 1 || (taken == 2 && expr)) return;
    expectType(typer,expr,expected,actual,what);
}

/* `.north` where `Direction?` is expected names Direction's case, unless the
 * optional has a case of that name. */
static RangeNode *caseContext(Typer *typer, RangeNode *enumeration, const char *name)
{
    if (!enumeration || enumCase(enumeration->resolvedDeclaration,name)) return enumeration;
    RangeNode *wrapped = optionalWrapped(typer,enumeration,NULL);
    return isEnum(wrapped) && enumCase(wrapped->resolvedDeclaration,name) ? wrapped : enumeration;
}

/* The law checks `value`: the literal itself, or `-literal` as one value. */
static int faceLiteral(const RangeNode *, const RangeNode *);

/* The literal macro `declaration` applies whose rule matches the literal's
 * spelling, or NULL: the rule that makes it a value of that declaration. */
static RangeNode *sharedLiteralRule(Typer *typer, RangeNode *declaration, RangeNode *literal)
{
    if (!declaration || !declaration->c || !typer->vm) return NULL;
    char *spelling = NULL;
    if (literal->kind == RangeNodeString) {
        if (!literal->source || literal->spanEnd <= literal->spanStart) return NULL;
        spelling = (char *)rangeArenaIntern(typer->report->arena,literal->source + literal->spanStart,literal->spanEnd - literal->spanStart);
    } else spelling = (char *)literal->name;
    for (size_t i = 0; spelling && i < declaration->c->itemCount; ++i) {
        RangeNode *macro = declaration->c->items[i]->resolvedDeclaration;
        if (macro && macro->kind == RangeNodeMacro && macro->literalPattern
            && literalMatch(typer->vm,literal,macro->literalPattern,spelling)) return macro;
    }
    return NULL;
}

/* A string literal a scalar takes is its one byte, as the integer literal
 * that runs in its place; the scalar's laws check that value. */
static RangeNode *byteLiteral(Typer *typer, RangeNode *literal, RangeNode *type)
{
    RangeNode *part = literal->itemCount == 1 ? literal->items[0] : NULL;
    if (!part || !(part->flags & RangeFlagLiteral) || part->integer != 1) {
        char name[160]; describeType(name,sizeof(name),type);
        typeError(typer,literal,"a string literal is %s only when it is one byte",name);
        return NULL;
    }
    RangeNode *declaration = type->resolvedDeclaration, *rule = NULL;
    for (size_t i = 0; declaration->c && i < declaration->c->itemCount; ++i) {
        RangeNode *macro = declaration->c->items[i]->resolvedDeclaration;
        if (macro && macro->kind == RangeNodeMacro && (macro->found & RangeFlagScalar) && !(macro->found & RangeFlagFloat)) rule = macro;
    }
    if (!rule) {
        char name[160]; describeType(name,sizeof(name),type);
        typeError(typer,literal,"a string literal is a byte of %s only when %s holds integers",name,name);
        return NULL;
    }
    RangeArena *arena = typer->report->arena;
    RangeNode *byte = rangeNodeCreate(arena,RangeNodeInteger,literal->path,literal->line,literal->column);
    byte->integer = (unsigned char)part->name[0];
    char digits[8]; snprintf(digits,sizeof(digits),"%lld",byte->integer);
    byte->name = rangeArenaIntern(arena,digits,strlen(digits));
    byte->resolvedDeclaration = rule;
    byte->resolvedType = declaration;
    finding(typer,byte)->type = type;
    finding(typer,literal)->lowered = byte;
    return byte;
}

/* Whether a construct applies the literal macro `rule`. */
static int sharesLiteral(const RangeNode *declaration, const RangeNode *rule)
{
    if (!declaration || declaration->kind != RangeNodeConstruct || !declaration->c) return 0;
    for (size_t i = 0; i < declaration->c->itemCount; ++i)
        if (declaration->c->items[i]->resolvedDeclaration == rule) return 1;
    return 0;
}

/* ---- what a name means ----
 * A function's name, where it is used, means one declaration, and one rule
 * finds it for a function called by name, a method, a function of a space
 * and an operator:
 *   1. The candidates are every function of that name in the nearest place
 *      that declares one: the receiver's type when the use has a receiver,
 *      else each enclosing declaration from the inside out, then the top
 *      level of the whole program. Nearer hides farther, and that is the
 *      only order there is.
 *   2. Those the use fits stay: its labels and count, then the types of its
 *      arguments, as far as what is written says them.
 *   3. One is the answer. When none fits, the first of the name is, and it
 *      reports why the use does not fit. When several fit, that is said:
 *      the order of the source never settles it. */
typedef struct { RangeNode *items[16]; size_t count; } Candidates;

static void candidatesIn(Candidates *named, RangeNode *owner, const char *name, size_t arity, int operator)
{
    for (size_t i = 0; owner && i < owner->itemCount; ++i)
        if (owner->items[i]->kind == RangeNodeFunction && same(owner->items[i]->name,name)
            && (!operator || owner->items[i]->itemCount == arity) && named->count < 16)
            named->items[named->count++] = owner->items[i];
}

static void candidates(Candidates *named, SourceReport *report, SourceScope *scope, RangeNode *owner, const char *name)
{
    named->count = 0;
    if (owner) { candidatesIn(named,owner,name,0,0); return; }
    for (; scope && !named->count; scope = scope->parent) candidatesIn(named,scope->owner,name,0,0);
    // A function outside every declaration is one of the whole program's.
    if (named->count && (named->items[0]->owner || named->items[0]->typeName)) return;
    named->count = 0;
    RangeNodes top = rangeGraphNamed(report->units,report->count,name);
    for (size_t i = 0; i < top.count && named->count < 16; ++i)
        if (top.items[i]->kind == RangeNodeFunction) named->items[named->count++] = top.items[i];
    if (named->count && named->items[0]->typeName) named->count = 1;
}

static RangeNode *lookupFunction(SourceReport *report, SourceScope *scope, const char *name)
{
    Candidates named;
    candidates(&named,report,scope,NULL,name);
    return named.count ? named.items[0] : NULL;
}

/* The labels and count of a call fit a function: an argument fills the next
 * open slot, or replaces the filled let it names. */
static int callFits(RangeNode *function, const RangeNode *call)
{
    if (call->itemCount < function->itemCount || call->itemCount > 64) return 0;
    RangeNode *inputs[64];
    callInputs(function,call,inputs);
    size_t slots = 0;
    int labels = 1;
    for (size_t j = 0; j < call->itemCount && labels; ++j)
        if (!inputs[j] || inputs[j]->kind != RangeNodeLet)
            labels = inputs[j] && inputs[j]->kind == RangeNodeParameter && argumentFits(call->items[j],function,slots++);
    return labels && slots == function->itemCount;
}

/* An argument's type where nothing is expected of it, asked without a word:
 * it is typed again with its parameter known, and that typing is what
 * reports. NULL where only what is expected of it gives it a type. */
static RangeNode *typeUnasked(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *context)
{
    if (expr && expr->kind == RangeNodeBindingArgument) expr = expr->a;
    RangeNode *plain = expr && expr->kind == RangeNodeUnary && same(expr->name,"-") && expr->a ? expr->a : expr;
    if (!expr || !scope || contextual(plain) || expr->kind == RangeNodeClosure || expr->kind == RangeNodeList
        || expr->kind == RangeNodeBlock) return NULL;
    typer->report->muted += 1;
    RangeNode *type = typeOf(typer,scope,expr,NULL,context);
    typer->report->muted -= 1;
    return type;
}

/* Whether an argument can be a `wanted`: its type, `known`, when it has one
 * of its own, by the rule every value is taken by; the types that take it
 * when it is a literal. With `defaults`, a literal is the type it is where
 * nothing gives it one. */
static int argumentAccepted(Typer *typer, RangeNode *wanted, RangeNode *argument, RangeNode *known, int defaults)
{
    if (!wanted || wanted->kind != RangeNodeSpecialization || !wanted->resolvedDeclaration
        || faceDeclaration(wanted->resolvedDeclaration)) return 1;
    if (known) return accepts(typer,wanted,known) != 0;
    RangeNode *literal = argument && argument->kind == RangeNodeUnary && same(argument->name,"-") && argument->a ? argument->a : argument;
    RangeNode *rule = literal && isLiteral(literal) && !literalWord(literal) ? literal->resolvedDeclaration : NULL;
    if (!rule || !rule->literalDefault) return 1;
    RangeNode *held = optionalWrapped(typer,wanted,NULL);
    for (RangeNode *type = wanted; type; type = type == wanted ? held : NULL) {
        RangeNode *declaration = type->kind == RangeNodeSpecialization ? type->resolvedDeclaration : NULL;
        if (!declaration || macroUnion(type) || declaration == rule->literalDefault) return 1;
        if (!defaults && (sharesLiteral(declaration,rule) || sharedLiteralRule(typer,declaration,literal))) return 1;
    }
    return 0;
}

/* The types a call's arguments are written with fit a function's parameters. */
static int typesFit(Typer *typer, RangeNode *function, RangeNode *receiver, RangeNode *call, RangeNode **known, int defaults)
{
    if (genericTemplate(function)) return 1;
    RangeNode *inputs[64];
    callInputs(function,call,inputs);
    SourceScope ownerScope = {.owner=receiver && receiver->kind == RangeNodeSpecialization ? receiver->resolvedDeclaration : NULL};
    SourceScope functionScope = {.owner=function,.parent=ownerScope.owner ? &ownerScope : NULL};
    for (size_t j = 0; j < call->itemCount; ++j) {
        if (!inputs[j] || inputs[j]->kind != RangeNodeParameter || !inputs[j]->b) continue;
        if (!argumentAccepted(typer,declaredTypeIn(typer,&functionScope,inputs[j],receiver),call->items[j]->a,known[j],defaults)) return 0;
    }
    return 1;
}

/* Step 2 for types, on the candidates the labels left: those that take the
 * arguments' types, then, when a literal still leaves several, those that
 * take it as its own type. Nothing is dropped when that would leave none. */
static void narrowByTypes(Typer *typer, SourceScope *scope, Candidates *fit, RangeNode *receiver, RangeNode *self,
                          RangeNode *context, RangeNode *call)
{
    RangeNode *known[64];
    if (fit->count < 2) return;
    for (size_t j = 0; j < call->itemCount; ++j) known[j] = typeUnasked(typer,scope,call->items[j]->a,context);
    for (int defaults = 0; defaults < 2 && fit->count > 1; ++defaults) {
        Candidates typed = {.count=0};
        for (size_t i = 0; i < fit->count; ++i) {
            RangeNode *function = fit->items[i];
            if (typesFit(typer,function,receiver ? receiver : function->typeName ? self : NULL,call,known,defaults))
                typed.items[typed.count++] = function;
        }
        if (typed.count) *fit = typed;
    }
}

/* The function a call means. `owner` is the receiver's declaration and
 * `receiver` its type; without one, `scope` is where the call is written and
 * `self` the type its method runs in, which is also what its arguments are
 * typed in. With no `call`, the first of the name. `at` is where several
 * fitting is reported; a caller that only asks again what typing decided
 * gives none. */
RangeNode *calledFunction(Typer *typer, SourceReport *report, SourceScope *scope, RangeNode *owner, RangeNode *receiver,
                          RangeNode *self, const char *name, RangeNode *call, RangeNode *at)
{
    Candidates named, fit = {.count=0};
    candidates(&named,report,scope,owner,name);
    if (!named.count || !call) return named.count ? named.items[0] : NULL;
    for (size_t i = 0; i < named.count; ++i) if (callFits(named.items[i],call)) fit.items[fit.count++] = named.items[i];
    if (!fit.count) return named.items[0];
    if (typer && scope) narrowByTypes(typer,scope,&fit,receiver,self,self,call);
    if (fit.count > 1 && typer && at) {
        RangeNode *first = fit.items[0], *other = fit.items[1];
        if (first->itemCount && other->itemCount && inputLabel(first->items[0]) && inputLabel(other->items[0])
            && !sameInputLabel(first->items[0],other->items[0]))
            typeError(typer,at,"this call fits '%s' with '%s' and with '%s': write the label of its first argument",name,
                      inputLabel(first->items[0]),inputLabel(other->items[0]));
        else typeError(typer,at,"this call fits the '%s' at %s:%d and the one at %s:%d, and nothing written says which: "
                       "make an argument by its type, as in 'Length(8.0)'",name,first->path,first->line,other->path,other->line);
    }
    return fit.items[0];
}

/* `a + b` calls the function named by the operator, `+`, that a's type
 * declares, with b as its one argument; `-a` calls the `-` that takes none.
 * It is found as any function is: the candidates are the type's functions of
 * that symbol and count, and b's type chooses among several. `right` is b's
 * type when it is known already, `written` b as it is written, typed in
 * `context` when its type has to be asked. */
RangeNode *operatorMeant(Typer *typer, SourceScope *scope, RangeNode *left, const char *symbol, size_t arity,
                         RangeNode *written, RangeNode *right, RangeNode *context, RangeNode *at)
{
    Candidates fit = {.count=0};
    if (!left || left->kind != RangeNodeSpecialization || !left->resolvedDeclaration
        || (left->resolvedDeclaration->kind != RangeNodeConstruct && left->resolvedDeclaration->kind != RangeNodeEnum)) return NULL;
    candidatesIn(&fit,left->resolvedDeclaration,symbol,arity,1);
    SourceScope ownerScope = {.owner=left->resolvedDeclaration};
    if (typer && arity && fit.count > 1 && !right) right = typeUnasked(typer,scope,written,context);
    for (int defaults = 0; typer && arity && defaults < 2 && fit.count > 1; ++defaults) {
        Candidates typed = {.count=0};
        for (size_t i = 0; i < fit.count; ++i) {
            SourceScope functionScope = {.owner=fit.items[i],.parent=&ownerScope};
            if (argumentAccepted(typer,declaredTypeIn(typer,&functionScope,fit.items[i]->items[0],left),written,right,defaults))
                typed.items[typed.count++] = fit.items[i];
        }
        if (typed.count) fit = typed;
    }
    if (fit.count > 1 && typer && at)
        typeError(typer,at,"'%s' here fits the one at %s:%d and the one at %s:%d, and nothing written says which: "
                  "make its right operand by its type, as in 'Length(8.0)'",symbol,fit.items[0]->path,fit.items[0]->line,
                  fit.items[1]->path,fit.items[1]->line);
    return fit.count ? fit.items[0] : NULL;
}

static RangeNode *typeLiteral(Typer *typer, RangeNode *literal, RangeNode *value, RangeNode *expected)
{
    RangeNode *rule = literal->resolvedDeclaration;
    // Another construct that applies a literal macro whose rule matches the
    // literal takes it where it is expected: a literal is shared by every
    // type that applies its macro, and its default is only what it is where
    // nothing gives it a type.
    RangeNode *wanted = optionalWrapped(typer,expected,NULL);
    if (!wanted) wanted = expected;
    if (wanted && wanted->kind == RangeNodeSpecialization && wanted->resolvedDeclaration
        && wanted->resolvedDeclaration->kind == RangeNodeConstruct && !faceDeclaration(wanted->resolvedDeclaration)
        && (!rule || wanted->resolvedDeclaration != rule->literalDefault)) {
        RangeNode *shared = sharedLiteralRule(typer,wanted->resolvedDeclaration,literal);
        if (shared) {
            // A literal resolution left unresolved, as in an attribute a macro
            // emits, is a literal of the rule that matched it.
            if (!literal->resolvedDeclaration) literal->resolvedDeclaration = shared;
            RangeNode *type = wanted;
            RangeNode *held = value;
            if (literal->kind == RangeNodeString && scalarDeclaration(type->resolvedDeclaration)) {
                held = byteLiteral(typer,literal,type);
                if (!held) return NULL;
            }
            queueLaws(typer,type,held,held == value ? value : literal);
            finding(typer,literal)->type = type;
            return type;
        }
    }
    if (!rule || !rule->literalDefault) return NULL;
    // A literal of T, when every type T admits is written with it: each use
    // types it again as its own type, whose laws check it there.
    if (faceLiteral(expected,rule)) {
        finding(typer,literal)->type = expected;
        return expected;
    }
    RangeNode *declaration = rule->literalDefault, *type;
    RangeNode *wrapped = optionalWrapped(typer,expected,NULL);
    if (wrapped && expected->resolvedDeclaration != declaration) expected = wrapped; /* promoted where it is used */
    // Literals are shared: where a type that applies the same literal macro,
    // such as Length applying @float, is expected, the literal is that type.
    if (expected && expected->kind == RangeNodeSpecialization && sharesLiteral(expected->resolvedDeclaration,rule))
        declaration = expected->resolvedDeclaration;
    if (expected && expected->kind == RangeNodeSpecialization && expected->resolvedDeclaration == declaration) type = expected;
    else type = specialize(typer,NULL,declaration,NULL,NULL,literal);
    // A case is named by a word; no case is spelled as a number or a string.
    if (type && declaration->kind == RangeNodeEnum) typeError(typer,value,"this literal names no case of %s",declaration->name);
    else if (type) queueLaws(typer,type,value,value);
    // C reads a float literal at its type's width; too large, it holds no value.
    RangeNode *width = type && literal->kind == RangeNodeFloat && floatDeclaration(declaration) ? scalarGeneric(type,"bits") : NULL;
    long long raw;
    if (width && width->kind == RangeNodeInteger && !floatLiteralBits(literal->name,(int)width->integer,&raw)) {
        char name[160]; describeType(name,sizeof(name),type);
        typeError(typer,value,"%s does not fit %s",literal->name,name);
    }
    finding(typer,literal)->type = type;
    return type;
}

/* Construction inputs: let, state, and binding members that are neither
 * builtin nor @many storage, which starts empty. A member with a default is
 * optional; one without is required; a binding has none. */
int constructionInput(const RangeNode *member)
{
    return (member->kind == RangeNodeLet || member->kind == RangeNodeState || member->kind == RangeNodeBinding)
        && !builtinMember(member) && !(member->flags & RangeFlagMany);
}

/* `let v: T?` written without a value: it starts as the optional's case
 * without a payload, which typing records beside it. */
static int optionalWithoutValue(const RangeNode *node)
{
    return (node->kind == RangeNodeLet || node->kind == RangeNodeState) && node->typeName
        && (node->flags & RangeFlagOptional) && !(node->flags & RangeFlagApplication)
        && !node->rhsReference && !node->a && !node->itemCount;
}

/* A local's value, or a member's default: what typing recorded beside the
 * declaration; else an inferred RHS; the declaration itself for a
 * construction; or a copied name. A bare type reference or a type path is a
 * requirement and supplies nothing. */
RangeNode *declarationValue(RangeNode *key, RangeNode *node)
{
    RangeFacts *facts = found(key,node);
    if (facts->lowered) return facts->lowered;
    if (facts->found & RangeFlagRequired) return NULL;
    if (!node->typeName) return rangeNodeRHS(node);
    if (node->flags & RangeFlagApplication) return node;
    RangeNode *copied = node->rhsReference ? found(key,node->rhsReference)->resolvedDeclaration : NULL;
    return copied && (rangeNodeDeclaresValue(copied->kind) || copied->kind == RangeNodeParameter) ? node->rhsReference : NULL;
}

/* ---- bindings ----
 * A binding member reads and writes a state of its owner: it is given one
 * at construction, written `$place`, where place is a state local, a state
 * member path whose root is a state, or another binding. Natively it holds
 * the address of that cell. A value holding a binding, through its own
 * construct or a stored member or payload field, lives no longer than the
 * states it binds: where it is returned or stored is checked once every body
 * is typed (see "what a held binding binds"). */

typedef struct { RangeNode *seen[64]; size_t count; } Holding;

/* A binding: a construct's binding member, or a function's binding
 * parameter. Either reads and writes the state passed to it with $. */
static int bindingInput(const RangeNode *declaration)
{
    return declaration && (declaration->kind == RangeNodeBinding
                           || (declaration->kind == RangeNodeParameter && (declaration->flags & RangeFlagBinding)));
}

static int holdsBindingIn(Typer *typer, RangeNode *type, Holding *visit)
{
    if (!type || type->kind != RangeNodeSpecialization) return 0;
    RangeNode *declaration = type->resolvedDeclaration;
    if (graphConstruct(typer,declaration) || declaration->kind == RangeNodeMacro) return 0;
    for (size_t i = 0; i < visit->count; ++i) if (visit->seen[i] == type) return 0;
    if (visit->count == sizeof(visit->seen)/sizeof(*visit->seen)) return 0;
    visit->seen[visit->count++] = type;
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *item = declaration->items[i];
        if (item->kind == RangeNodeEnumCase) {
            for (size_t j = 0; j < item->itemCount; ++j)
                if (holdsBindingIn(typer,memberTypeIn(typer,type,item->items[j]),visit)) return 1;
            continue;
        }
        if (item->kind == RangeNodeBinding) return 1;
        if ((item->kind != RangeNodeLet && item->kind != RangeNodeState) || builtinMember(item)) continue;
        RangeNode *held = item->flags & RangeFlagMany ? manyElement(typer,type,item) : memberTypeIn(typer,type,item);
        if (holdsBindingIn(typer,held,visit)) return 1;
    }
    return 0;
}

static int holdsBinding(Typer *typer, RangeNode *type)
{
    Holding visit = {.count=0};
    return holdsBindingIn(typer,type,&visit);
}

/* `cart.count` as written: a name and its member path, or NULL. */
static const char *placeText(Typer *typer, RangeNode *place)
{
    if (!place || !place->name) return NULL;
    if (place->kind == RangeNodeName) return place->name;
    if (place->kind != RangeNodeMemberAccess) return NULL;
    const char *owner = placeText(typer,place->a);
    if (!owner) return NULL;
    size_t length = strlen(owner) + strlen(place->name) + 2;
    char *text = rangeArenaAllocate(typer->report->arena,length);
    snprintf(text,length,"%s.%s",owner,place->name);
    return text;
}

/* The place a value binds, as written where it was made, when typing can
 * follow it there: through locals' values and construction arguments. */
static const char *boundPlace(Typer *typer, RangeNode *node, unsigned depth)
{
    if (!node || depth > 16) return NULL;
    if (node->kind == RangeNodeBindingArgument) return placeText(typer,node->a);
    if (node->kind == RangeNodeName) {
        RangeNode *declaration = found(typer->key,node)->resolvedDeclaration;
        if (!declaration || (declaration->kind != RangeNodeLet && declaration->kind != RangeNodeState && declaration->kind != RangeNodeDerived))
            return NULL;
        RangeNode *value = declarationValue(typer->key,declaration);
        if (value != declaration) return boundPlace(typer,value,depth + 1);
        for (size_t i = 0; i < declaration->itemCount; ++i) {
            const char *bound = boundPlace(typer,declaration->items[i]->a,depth + 1);
            if (bound) return bound;
        }
        return NULL;
    }
    if (node->kind == RangeNodeClosure || node->kind == RangeNodeFunction) return NULL;
    const char *bound = boundPlace(typer,node->a,depth + 1);
    if (!bound) bound = boundPlace(typer,found(typer->key,node)->lowered,depth + 1);
    for (size_t i = 0; !bound && i < node->itemCount; ++i) bound = boundPlace(typer,node->items[i],depth + 1);
    return bound;
}

/* A value holding a binding reaches somewhere that outlives the block it was made in. */
static void bindingEscape(Typer *typer, RangeNode *at, RangeNode *value)
{
    const char *bound = boundPlace(typer,value,0);
    const char *name = value && value->kind == RangeNodeName ? value->name : NULL;
    if (name && bound) typeError(typer,at,"'%s' holds a binding to '%s' and cannot outlive it",name,bound);
    else if (name) typeError(typer,at,"'%s' holds a binding and cannot outlive the state it binds",name);
    else if (bound) typeError(typer,at,"this value holds a binding to '%s' and cannot outlive it",bound);
    else typeError(typer,at,"this value holds a binding and cannot outlive the state it binds");
}

/* `$amount` as a binding input: the place it names is a state local, a
 * path of state members from a state, or a binding; a member of the receiver
 * only in a method or a derived member, whose receiver is then a state. Its
 * type is the binding's own. */
static RangeNode *typeBindingArgument(Typer *typer, SourceScope *scope, RangeNode *argument, RangeNode *expected,
                                      const char *what, RangeNode *context)
{
    RangeNode *place = argument->a;
    RangeNode *actual = typeOf(typer,scope,place,NULL,context);
    finding(typer,argument)->type = actual;
    for (RangeNode *step = place;; step = step->a) {
        if (!step || (step->kind != RangeNodeName && step->kind != RangeNodeMemberAccess) || found(typer->key,step)->lowered) {
            typeError(typer,argument,"$ binds to a state; this is an expression");
            return actual;
        }
        RangeNode *declaration = found(typer->key,step)->resolvedDeclaration;
        if (!declaration) return actual; /* reported where it is resolved */
        if (bindingInput(declaration)) break; /* the owner's cell, whoever holds the binding */
        if (declaration->kind != RangeNodeState) {
            if (declaration->kind == RangeNodeDerived) typeError(typer,argument,"$ binds to a state; '%s' is derived",step->name);
            else typeError(typer,argument,"$ binds to a state; '%s' is a %s",step->name,rangeNodeKindName(declaration->kind));
            return actual;
        }
        if (step->kind == RangeNodeName) {
            RangeNode *owner = typer->function ? typer->function->owner : NULL;
            int member = 0;
            for (SourceScope *at = scope; at && !member; at = at->parent)
                member = at->owner && (at->owner->kind == RangeNodeConstruct) && memberOf(at->owner,declaration);
            RangeNode *deriving = typer->deriving ? typer->deriving->owner : NULL;
            if (member && !(owner && memberOf(owner,declaration)) && !(deriving && memberOf(deriving,declaration)))
                typeError(typer,argument,"$ binds to a state; '%s' is a member here, and only a method or a derived member passes its receiver's state",step->name);
            break;
        }
    }
    expectType(typer,argument,expected,actual,what);
    return actual;
}

/* An argument that is not written as the input it stands for asks: with its
 * label, or with none where the input hides it. */
static void refuseLabel(Typer *typer, RangeNode *argument, size_t index, const char *callee, const RangeNode *input)
{
    if (inputLabel(input)) typeError(typer,argument,"argument %zu of '%s' requires label '%s'",index + 1,callee,inputLabel(input));
    else typeError(typer,argument,"argument %zu of '%s' takes no label: '%s' is declared with '_' before it",index + 1,callee,input->name);
}

/* `Point(x: 1, y: 2)`: each argument names the member it populates, and is
 * typed with that member's type in this specialization. */
static RangeNode *typeConstructionOf(Typer *typer, SourceScope *scope, RangeNode *at, RangeNode *type,
                                     RangeNode **arguments, size_t count, RangeNode *context)
{
    if (!type) return NULL;
    RangeNode *declaration = type->resolvedDeclaration;
    if (faceDeclaration(declaration)) {
        // `T(0)` is the literal, as `Int<bits: 8>(5)` is.
        RangeNode *given = count == 1 && !arguments[0]->name ? arguments[0]->a : NULL;
        RangeNode *literal = given && given->kind == RangeNodeUnary && same(given->name,"-") ? given->a : given;
        if (literal && isLiteral(literal) && faceLiteral(type,literalWord(literal) ? literalRule(literal->resolvedType) : literal->resolvedDeclaration)) {
            coerce(typer,given,type,typeOf(typer,scope,given,type,context),"the literal");
            return type;
        }
        typeError(typer,at,"%s cannot be constructed: a type parameter stands for any type its constraint admits, and their members differ",
                  declaration->name);
        return type;
    }
    if (declaration->kind == RangeNodeEnum) {
        // `Int?(maybe)` copies the enum value given, promoted if it is a Wrapped.
        // A case has one spelling, Light.red or .red in context, so
        // `Light(.red)` is not one.
        RangeNode *given = count == 1 ? arguments[0]->a : NULL;
        if (given && (given->kind == RangeNodeCase || (given->kind == RangeNodeCall && given->a && given->a->kind == RangeNodeCase))) {
            const char *name = given->kind == RangeNodeCase ? given->name : given->a->name;
            const char *written = at->typeName ? at->typeName : at->kind == RangeNodeCall && at->a && at->a->name ? at->a->name : declaration->name;
            const char *optional = (at->flags & RangeFlagOptional) || (at->kind == RangeNodeCall && at->a && (at->a->flags & RangeFlagOptional)) ? "?" : "";
            typeError(typer,at,"an enum value is written %s%s.%s, or .%s where the context names its type; %s%s(.%s) is not Range",
                      written,optional,name,name,written,optional,name);
            return type;
        }
        // An enum value is always a case. `Int?(5)` was a second spelling of
        // `Int?.present(5)`, and `Int?(maybe)` of letting the type be inferred.
        char t[160];
        {
            const char *written = at->typeName ? at->typeName : at->kind == RangeNodeCall && at->a && at->a->name ? at->a->name : declaration->name;
            const char *optional = (at->flags & RangeFlagOptional) || (at->kind == RangeNodeCall && at->a && (at->a->flags & RangeFlagOptional)) ? "?" : "";
            snprintf(t,sizeof(t),"%s%s",written,optional);
        }
        RangeNode *present = NULL;
        if (optionalWrapped(typer,type,&present))
            typeError(typer,at,"an enum is not constructed: write %s.%s(value), or bind the value directly to infer %s",
                      t,present->name,t);
        else if (uninhabited(type))
            typeError(typer,at,"an enum is not constructed, and %s has no cases, so it has no values",t);
        else
            typeError(typer,at,"an enum is not constructed: write %s.%s, or bind a value of %s directly",t,
                      declaration->itemCount ? declaration->items[0]->name : "case",t);
        return type;
    }
    char typeName[160]; describeType(typeName,sizeof(typeName),type);
    int hides = 0;
    for (size_t j = 0; j < declaration->itemCount; ++j) hides |= constructionInput(declaration->items[j]) && hidesLabel(declaration->items[j]);
    for (size_t i = 0; i < count; ++i) {
        RangeNode *argument = arguments[i], *member = NULL;
        if (hides && !argument->name) {
            // It fills the next input that hides its label; a trailing list the last a list can fill.
            int list = (argument->flags & RangeFlagImplicit) && argument->a && argument->a->kind == RangeNodeList;
            size_t place = 0, insertions = 0;
            for (size_t j = 0; j < i; ++j) place += !arguments[j]->name;
            for (size_t j = 0; j < declaration->itemCount && (list || !member); ++j) {
                RangeNode *candidate = declaration->items[j];
                if (!constructionInput(candidate) || !hidesLabel(candidate)) continue;
                RangeNode *held = list ? memberTypeIn(typer,type,candidate) : NULL;
                if (list ? held && held->kind == RangeNodeSpecialization && insertionFunction(held->resolvedDeclaration,&insertions) != NULL : !place--) member = candidate;
            }
            if (!member) { typeError(typer,argument,"%s has no other input without a label",typeName); continue; }
        } else if ((argument->flags & RangeFlagImplicit) && argument->a && argument->a->kind == RangeNodeList) {
            // A trailing list fills the unique collection input, including
            // when macros have added other inputs after it.
            for (size_t j = 0; j < declaration->itemCount; ++j) {
                RangeNode *candidate = declaration->items[j];
                if (!constructionInput(candidate) || candidate->kind == RangeNodeBinding) continue;
                RangeNode *held = memberTypeIn(typer,type,candidate);
                size_t insertions = 0;
                if (!held || held->kind != RangeNodeSpecialization || !insertionFunction(held->resolvedDeclaration,&insertions)) continue;
                if (member) { member = NULL; break; }
                member = candidate;
            }
            if (!member) { typeError(typer,argument,"%s needs exactly one collection input for a trailing list",typeName); continue; }
        } else if (!argument->name) {
            // Only the first argument may leave out its label, and it
            // fills the first input: `Text("Add one", size: 15.0)`.
            if (i) { typeError(typer,argument,"only the first argument of %s may be written without its label",typeName); continue; }
            for (size_t j = 0; j < declaration->itemCount && !member; ++j)
                if (constructionInput(declaration->items[j])) member = declaration->items[j];
            if (!member) { typeError(typer,argument,"%s has no input",typeName); continue; }
        } else for (size_t j = 0; j < declaration->itemCount; ++j)
            if (constructionInput(declaration->items[j]) && same(inputLabel(declaration->items[j]),argument->name)) member = declaration->items[j];
        if (!member) {
            RangeNode *named = findMember(declaration,argument->name);
            if (named && named->kind == RangeNodeDerived) typeError(typer,argument,"%s has no input '%s': it is derived",typeName,argument->name);
            else if (named && constructionInput(named)) refuseLabel(typer,argument,i,typeName,named);
            else typeError(typer,argument,"%s has no input '%s'",typeName,argument->name);
            continue;
        }
        for (size_t j = 0; j < i; ++j)
            if (found(typer->key,arguments[j])->resolvedDeclaration == member) typeError(typer,argument,"'%s' is supplied twice",calledName(member));
        finding(typer,argument)->resolvedDeclaration = member;
        listMeaning(typer->report,argument,argument->name,member);
        RangeNode *expected = memberTypeIn(typer,type,member);
        char what[200]; snprintf(what,sizeof(what),"input '%s' of %s",calledName(member),typeName);
        RangeNode *value = argument->a;
        if (member->kind == RangeNodeBinding) {
            // A binding is given a state with $, never a value.
            if (value && value->kind == RangeNodeBindingArgument) {
                (void)typeBindingArgument(typer,scope,value,expected,what,context);
                // The value built holds the state: a write through it is not seen where the state is declared.
                for (RangeNode *step = value->a; step && (step->kind == RangeNodeName || step->kind == RangeNodeMemberAccess);
                     step = step->kind == RangeNodeMemberAccess ? step->a : NULL) {
                    RangeNode *held = found(typer->key,step)->resolvedDeclaration;
                    if (held) held->found |= RangeFlagHeld;
                }
                continue;
            }
            (void)typeOf(typer,scope,value,expected,context);
            typeError(typer,argument,"'%s' is a binding; pass a state with $, as in $%s",calledName(member),
                      value && value->kind == RangeNodeName ? value->name : calledName(member));
            continue;
        }
        if (value && value->kind == RangeNodeBindingArgument) {
            (void)typeOf(typer,scope,value->a,NULL,context);
            typeError(typer,argument,"$%s passes a state to a binding; '%s' is not a binding",
                      placeText(typer,value->a) ? placeText(typer,value->a) : "",calledName(member));
            continue;
        }
        // `Float(n)`, `Int<bits: 8>(n)`: a number made from a value of
        // another number type is that value, converted. An integer literal
        // is an Int here, as it never fills a float, and so are those an
        // operator works with: `Int<bits: 8>(65536 % 100)` is 36.
        int number = !argument->name && count == 1 && scalarDeclaration(declaration);
        int own = number && value && value->kind == (floatDeclaration(declaration) ? RangeNodeInteger : RangeNodeBinary);
        RangeNode *actual = typeOf(typer,scope,value,own ? NULL : expected,context);
        if (number && actual && actual != expected && actual->kind == RangeNodeSpecialization && scalarDeclaration(actual->resolvedDeclaration)) {
            if (floatDeclaration(actual->resolvedDeclaration) && !floatDeclaration(declaration)) {
                char from[160]; describeType(from,sizeof(from),actual);
                typeError(typer,argument,"%s is not made from %s: how a fraction rounds to an integer is not decided",typeName,from);
            }
            continue;
        }
        coerce(typer,value,expected,actual,what);
    }
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *member = declaration->items[i];
        if (!constructionInput(member)) continue;
        (void)memberTypeIn(typer,type,member); /* its default, as this specialization has it */
        if (declarationValue(keyOf(declaration,type),member) || optionalWithoutValue(member)) continue;
        int supplied = 0;
        for (size_t j = 0; j < count; ++j) if (found(typer->key,arguments[j])->resolvedDeclaration == member) supplied = 1;
        if (!supplied) typeError(typer,at,"%s requires input '%s'",typeName,calledName(member));
    }
    return type;
}

static RangeNode *typeConstruction(Typer *typer, SourceScope *scope, RangeNode *at, const char *name, RangeNode *generics,
                                   int flags, RangeNode **arguments, size_t count, RangeNode *context)
{
    RangeNode *type = resolveTypeReference(typer,scope,name,generics,flags & ~RangeFlagApplication,context,at);
    return typeConstructionOf(typer,scope,at,type,arguments,count,context);
}

/* ---- generic functions ----
 * `first<Element> { let xs: Array<Element>;  … }` is specialized
 * per instantiation, as a construct is: each distinct set of type arguments
 * is one specialization of the declaration, into which its body is typed and
 * compiled with the type parameters naming those types, and the types it
 * mentions run their laws as any specialization does; what its returns give
 * there is its result there. Arguments are inferred from the call's
 * arguments, then, for a function C or a library declares, from the type the
 * context expects; `first<Int>(xs: a)` writes them. Its body is also checked once,
 * against its constraints (see "checked once"), and a type given for a
 * constrained type parameter must satisfy its constraint. */

static void typeFunction(Typer *, SourceScope *, RangeNode *, RangeNode *);
static RangeNode *callResult(Typer *, SourceScope *, RangeNode *, RangeNode *, RangeNode *);
static RangeNode *decidedResult(Typer *, RangeNode *, RangeNode *, RangeNode *);
static void checkMutations(Typer *, RangeNode *);

/* A generic function: checked once, then typed and compiled per specialization. */
int genericTemplate(const RangeNode *function)
{
    return function && function->kind == RangeNodeFunction && function->generics && function->generics->itemCount;
}

/* `scaled<factor: 2> { … }`: value generics, constants per
 * instantiation as a construct's are per specialization. */
static size_t valueGenericCount(const RangeNode *function)
{
    size_t count = 0;
    for (size_t i = 0; function->generics && i < function->generics->itemCount; ++i)
        count += function->generics->items[i]->kind != RangeNodeTypeParameter;
    return count;
}

static RangeNode *valueGeneric(const RangeNode *function, size_t index)
{
    for (size_t i = 0, k = 0; function->generics && i < function->generics->itemCount; ++i)
        if (function->generics->items[i]->kind != RangeNodeTypeParameter && k++ == index) return function->generics->items[i];
    return NULL;
}

static size_t valueGenericIndex(const RangeNode *function, const char *name)
{
    for (size_t i = 0, k = 0; function->generics && i < function->generics->itemCount; ++i) {
        if (function->generics->items[i]->kind == RangeNodeTypeParameter) continue;
        if (same(function->generics->items[i]->name,name)) return k;
        ++k;
    }
    return SIZE_MAX;
}

static int sameLiteral(const RangeNode *a, const RangeNode *b)
{
    RangeNodeKind ka, kb; long long ia, ib; const char *ta, *tb;
    if (!lawInputs(a,&ka,&ia,&ta) || !lawInputs(b,&kb,&ib,&tb)) return a == b;
    return ka == kb && ia == ib && (ta == tb || (ta && tb && !strcmp(ta,tb)));
}

static size_t typeParameterIndex(const RangeNode *function, const char *name)
{
    for (size_t i = 0, k = 0; function->generics && i < function->generics->itemCount; ++i) {
        if (function->generics->items[i]->kind != RangeNodeTypeParameter) continue;
        if (same(function->generics->items[i]->name,name)) return k;
        ++k;
    }
    return SIZE_MAX;
}

static size_t typeParameterCount(const RangeNode *function)
{
    size_t count = 0;
    for (size_t i = 0; function->generics && i < function->generics->itemCount; ++i)
        count += function->generics->items[i]->kind == RangeNodeTypeParameter;
    return count;
}

static const char *typeParameterName(const RangeNode *function, size_t index)
{
    for (size_t i = 0, k = 0; function->generics && i < function->generics->itemCount; ++i)
        if (function->generics->items[i]->kind == RangeNodeTypeParameter && k++ == index) return function->generics->items[i]->name;
    return "?";
}

/* Whether a written type, such as Array<Element>?, mentions a type parameter. */
static int mentionsParameter(const RangeNode *function, const char *name, const RangeNode *generics)
{
    if (typeParameterIndex(function,name) != SIZE_MAX) return 1;
    for (size_t i = 0; generics && i < generics->itemCount; ++i) {
        const RangeNode *argument = generics->items[i]->a;
        if (!generics->items[i]->name && argument && argument->kind == RangeNodeName
            && mentionsParameter(function,argument->name,argument->generics)) return 1;
    }
    // A function type's result, as in (Element) -> Result.
    const RangeNode *result = generics && same(generics->name,"functionType") ? generics->a : NULL;
    return result && mentionsParameter(function,result->name,result->generics);
}

/* ---- constraints ----
 * `<T: @integer>`: T admits the types that apply @integer, and `<T: Int |
 * Float>` those two types alone. `&` admits the types both sides admit and
 * `|` those either side admits. The macro types
 * a constraint names are found by name: a macro declared for several target
 * kinds, such as @equatable on Construct and on Enum, is one macro type. */

static int constraintAtom(const RangeNode *constraint)
{
    return constraint->kind == RangeNodeName;
}

static int constraintJoin(const RangeNode *constraint, const char *symbol)
{
    return constraint->kind == RangeNodeBinary && same(constraint->name,symbol);
}

/* The constraint as written: `@integer & (@a | @b)`. */
static size_t describeConstraint(char *out, size_t size, const RangeNode *constraint, int grouped)
{
    if (constraintAtom(constraint) && !(constraint->flags & RangeFlagMacroType)) {
        const RangeNode *type = found(NULL,(RangeNode *)constraint)->type;
        if (!type || (type->kind == RangeNodeSpecialization && bareSpecialization(type)))
            return (size_t)snprintf(out,size,"%s",constraint->name);
        describeType(out,size,type);
        return strlen(out);
    }
    if (constraintAtom(constraint)) return (size_t)snprintf(out,size,"@%s",constraint->name);
    size_t n = grouped ? (size_t)snprintf(out,size,"(") : 0;
    int inner = constraintJoin(constraint,"&");
    if (n < size) n += describeConstraint(out + n,size - n,constraint->a,inner && constraintJoin(constraint->a,"|"));
    if (n < size) n += (size_t)snprintf(out + n,size - n," %s ",constraint->name);
    if (n < size) n += describeConstraint(out + n,size - n,constraint->b,inner && constraintJoin(constraint->b,"|"));
    if (grouped && n < size) n += (size_t)snprintf(out + n,size - n,")");
    return n;
}

/* Whether a declaration applies a macro of this name, where it is declared
 * or through an extension. */
static int appliesNamed(const RangeNode *declaration, const char *name)
{
    for (size_t i = 0; declaration && declaration->c && i < declaration->c->itemCount; ++i) {
        const RangeNode *macro = declaration->c->items[i]->resolvedDeclaration;
        if (macro && macro->kind == RangeNodeMacro && same(macro->name,name)) return 1;
    }
    return 0;
}

/* The types a constraint of `declaration` names, each resolved once, where
 * the declaration stands, and kept beside its name. A type whose own
 * constraint is being resolved here is left until that is done. */
static void resolveConstraint(Typer *typer, RangeNode *declaration, RangeNode *constraint)
{
    if (!constraint) return;
    if (!constraintAtom(constraint)) {
        resolveConstraint(typer,declaration,constraint->a);
        resolveConstraint(typer,declaration,constraint->b);
        return;
    }
    RangeFacts *facts = found(NULL,constraint);
    if ((constraint->flags & RangeFlagMacroType) || (facts->found & RangeFlagTyped)) return;
    facts->found |= RangeFlagTyped;
    SourceScope ownerScope = {.owner=declaration->owner};
    SourceScope scope = {.owner=declaration,.parent=declaration->owner ? &ownerScope : NULL};
    RangeNode *key = typer->key;
    typer->key = NULL;
    facts->type = resolveTypeReference(typer,&scope,constraint->name,constraint->generics,constraint->flags,NULL,constraint);
    typer->key = key;
}

static int admits(const RangeNode *, const RangeNode *);

/* Constraints known of one type, innermost first. */
typedef struct Given {
    const RangeNode *constraint;
    const struct Given *next;
} Given;

/* Whether a type of which these single macro types and types are known is
 * one the constraint admits. */
static int givenAdmits(const RangeNode *constraint, const Given *known)
{
    if (constraintJoin(constraint,"&")) return givenAdmits(constraint->a,known) && givenAdmits(constraint->b,known);
    if (constraintJoin(constraint,"|")) return givenAdmits(constraint->a,known) || givenAdmits(constraint->b,known);
    for (; known; known = known->next) {
        if (!(known->constraint->flags & RangeFlagMacroType)) {
            if (admits(constraint,found(NULL,(RangeNode *)known->constraint)->type)) return 1;
        } else if ((constraint->flags & RangeFlagMacroType) && same(known->constraint->name,constraint->name)) return 1;
    }
    return 0;
}

/* Whether every type the open constraints admit together is one the
 * constraint admits: `&` gives both its sides, and `|` is followed into
 * each side in turn. */
static int constraintAdmits(const RangeNode *constraint, const Given *open, const Given *known)
{
    if (!open) return givenAdmits(constraint,known);
    const RangeNode *given = open->constraint;
    Given left = {given->a,open->next}, right = {given->b,open->next};
    if (constraintJoin(given,"|")) return constraintAdmits(constraint,&left,known) && constraintAdmits(constraint,&right,known);
    if (constraintJoin(given,"&")) {
        left.next = &right;
        return constraintAdmits(constraint,&left,known);
    }
    Given atom = {given,known};
    return constraintAdmits(constraint,open->next,&atom);
}

/* Whether a type is one the constraint admits. A type parameter, in a body
 * checked once, is when every type its own constraint admits is. */
static int admits(const RangeNode *constraint, const RangeNode *type)
{
    if (!type) return 0;
    if (type->kind == RangeNodeSpecialization && faceDeclaration(type->resolvedDeclaration)) {
        Given own = {type->resolvedDeclaration->owner->a,NULL};
        return own.constraint && constraintAdmits(constraint,&own,NULL);
    }
    if (constraintJoin(constraint,"&")) return admits(constraint->a,type) && admits(constraint->b,type);
    if (constraintJoin(constraint,"|")) return admits(constraint->a,type) || admits(constraint->b,type);
    if (!(constraint->flags & RangeFlagMacroType)) return type == found(NULL,(RangeNode *)constraint)->type;
    return type->kind == RangeNodeSpecialization && appliesNamed(type->resolvedDeclaration,constraint->name);
}

/* Whether a type given for a constrained type parameter of `declaration`,
 * at `at`, is one it admits; reported when not. */
static int checkConstraint(Typer *typer, RangeNode *declaration, RangeNode *generic, RangeNode *type, RangeNode *at)
{
    RangeNode *constraint = generic->kind == RangeNodeTypeParameter ? generic->a : NULL;
    resolveConstraint(typer,declaration,constraint);
    if (!constraint || !type || admits(constraint,type)) return 1;
    char wanted[160], given[160];
    describeConstraint(wanted,sizeof(wanted),constraint,0);
    describeType(given,sizeof(given),type);
    if (type->kind == RangeNodeSpecialization && faceDeclaration(type->resolvedDeclaration)) {
        const RangeNode *own = type->resolvedDeclaration->owner->a;
        char has[160];
        if (own) describeConstraint(has,sizeof(has),own,0);
        if (own) typeError(typer,at,"'%s' requires %s: %s; %s: %s admits types that do not satisfy it",
                           declaration->name,generic->name,wanted,given,has);
        else typeError(typer,at,"'%s' requires %s: %s; %s has no constraint, so it admits every type",
                       declaration->name,generic->name,wanted,given);
    } else if (constraintAtom(constraint) && (constraint->flags & RangeFlagMacroType))
        typeError(typer,at,"'%s' requires %s: %s; %s does not apply %s",declaration->name,generic->name,wanted,given,wanted);
    else typeError(typer,at,"'%s' requires %s: %s; %s does not satisfy it",declaration->name,generic->name,wanted,given);
    return 0;
}

/* Bind the type parameters a written type mentions by matching it against a
 * type: `Array<Element>` against Array<Int> binds Element to Int, and
 * `Element?` binds it to the wrapped type, or to a plain value promoted there.
 * Returns 0 when a parameter is already bound to another type. */
static int unifyType(Typer *typer, RangeNode *function, const char *name, RangeNode *generics, int flags,
                     RangeNode *actual, RangeNode **bound, size_t *conflict)
{
    // A function type binds through its parameter types and its result:
    // `(Element) -> Result` against (Int) -> Bool binds Result to Bool.
    if ((flags & RangeFlagFunction) && generics) {
        if (!isFunctionType(actual)) return 1; /* coercion reports it */
        for (size_t i = 0; i < generics->itemCount && i < actual->itemCount; ++i) {
            RangeNode *part = generics->items[i]->a;
            if (!unifyType(typer,function,part->name,part->generics,part->flags,actual->items[i],bound,conflict)) return 0;
        }
        RangeNode *result = generics->a;
        return !result || unifyType(typer,function,result->name,result->generics,result->flags,actual->a,bound,conflict);
    }
    // A type parameter binds to any type.
    if (!actual || actual->kind != RangeNodeSpecialization) return 1;
    if ((flags & RangeFlagOptional) && actual->kind == RangeNodeSpecialization) {
        RangeNode *wrapped = optionalWrapped(typer,actual,NULL);
        if (wrapped) actual = wrapped;
    }
    size_t index = typeParameterIndex(function,name);
    if (index != SIZE_MAX && !generics) {
        if (!bound[index]) { bound[index] = actual; return 1; }
        if (bound[index] == actual) return 1;
        *conflict = index;
        return 0;
    }
    if (!generics || actual->kind != RangeNodeSpecialization) return 1;
    SourceScope scope = {.owner=function};
    RangeNode *declaration = dottedLookup(typer->report,&scope,name,2);
    if (!declaration || actual->resolvedDeclaration != declaration || !actual->values) return 1; /* coercion reports it */
    size_t position = 0;
    for (size_t i = 0; i < generics->itemCount; ++i) {
        RangeNode *argument = generics->items[i];
        if (argument->name || !argument->a || argument->a->kind != RangeNodeName) continue;
        for (size_t j = 0, k = 0; j < declaration->generics->itemCount; ++j) {
            if (declaration->generics->items[j]->kind != RangeNodeTypeParameter || k++ != position) continue;
            if (!unifyType(typer,function,argument->a->name,argument->a->generics,argument->a->flags,actual->values[j],bound,conflict))
                return 0;
        }
        ++position;
    }
    return 1;
}

/* A written type of the declaration, with the type parameters bound so far
 * standing for their types; NULL while one it mentions is unbound, which
 * resolves to no type. */
static RangeNode *boundType(Typer *typer, RangeNode *function, const char *name, RangeNode *generics, int flags,
                            RangeNode **bound, RangeNode *at, RangeNode *receiver)
{
    // The types bound so far, as a specialization of the function that is
    // not interned: typing reads its type parameters there.
    RangeArena *arena = typer->report->arena;
    RangeNode *partial = rangeNodeCreate(arena,RangeNodeSpecialization,function->path,function->line,function->column);
    partial->name = function->name;
    partial->resolvedDeclaration = function;
    partial->outer = receiver;
    partial->values = genericValues(arena,function);
    for (size_t i = 0, k = 0; i < function->generics->itemCount; ++i)
        if (function->generics->items[i]->kind == RangeNodeTypeParameter) partial->values[i] = bound[k++];
    // A method's types also name its receiver's type parameters.
    SourceScope ownerScope = {.owner=receiver ? receiver->resolvedDeclaration : NULL};
    SourceScope scope = {.owner=function,.parent=receiver ? &ownerScope : NULL};
    RangeNode *key = typer->key;
    typer->key = partial;
    RangeNode *type = resolveTypeReference(typer,&scope,name,generics,flags,receiver,at);
    typer->key = key;
    return type;
}

/* The specialization of a generic function for these generic values, of
 * these types for its value generics, within its receiver's specialization.
 * Its body is typed into it on first use. */
static void typeInstance(Typer *typer, RangeNode *specialization, RangeNode *function, RangeNode **types, RangeNode *receiver)
{
    // Interned before its body is typed, so a recursive call finds it. A
    // method's specialization is typed in its receiver's.
    TyperContext outer = typerSave(typer);
    typer->key = specialization;
    for (size_t i = 0; i < function->generics->itemCount; ++i) /* a value generic is the constant it was made for */
        if (function->generics->items[i]->kind != RangeNodeTypeParameter) finding(typer,function->generics->items[i])->type = types[i];
    SourceScope ownerScope = {.owner=receiver ? receiver->resolvedDeclaration : NULL};
    typeFunction(typer,receiver ? &ownerScope : NULL,function,receiver);
    typerRestore(typer,outer);
}

static RangeNode *instantiate(Typer *typer, RangeNode *function, RangeNode **values, RangeNode **types, RangeNode *at,
                              RangeNode *receiver)
{
    int created = 0;
    RangeNode *specialization = internSpecialization(typer,function,values,receiver,at,&created);
    if (created) typeInstance(typer,specialization,function,types,receiver);
    return specialization;
}

static int sameTypeSyntax(const RangeNode *, const RangeNode *);

/* ---- faces ----
 * What a generic body may use on T is the face of T's constraint. A macro's
 * face is what the #graph blocks among its body's statements emit into its
 * target, read with #target.name as T: every type that applies the macro
 * has those members. A block inside a branch, loop, or closure is emitted
 * for some targets only, so it is not part of the face. A declared type's
 * face is its own members and functions, with T where they name that type.
 * `&` has both faces; `|`, and a macro declared for several target kinds,
 * what both share.
 *
 * A face is a construct named for what it stands for, outside the program,
 * holding the emitted members' signatures. A face of type parameter T is
 * the type T stands for while its body is checked; any other name, such as
 * a macro type's, makes a face of that name. */

static RangeNode *faceMembers(Typer *, RangeNode *, const char *, RangeNode *, unsigned);

/* The first splice in a #graph block other than #target.name. */
static RangeNode *faceSplice(RangeNode *node)
{
    if (!node || node->kind == RangeNodeMacro) return NULL;
    if (spliceChain(node)) {
        int name = node->kind == RangeNodeMemberAccess && node->a && node->a->kind == RangeNodeEnvironment
            && same(node->a->name,"target") && same(node->name,"name");
        return name ? NULL : node;
    }
    RangeNode *found = NULL;
    if ((found = faceSplice(node->a)) || (found = faceSplice(node->b)) || (found = faceSplice(node->c))
        || (found = faceSplice(node->generics)) || (found = faceSplice(node->annotations))
        || (found = faceSplice(node->rhsReference))) return found;
    for (size_t i = 0; i < node->itemCount; ++i) if ((found = faceSplice(node->items[i]))) return found;
    return NULL;
}

/* The first name a written type mentions that nothing declares where the
 * face stands: its own type, its members, the function's generics, or the
 * program's top-level declarations. */
static const char *faceForeign(Typer *typer, SourceScope *scope, const char *name, RangeNode *generics, int flags)
{
    if (!name || !*name || (flags & RangeFlagMacroType)) return NULL;
    if (!(flags & RangeFlagFunction) && !dottedLookup(typer->report,scope,name,2) && !sourceLookup(typer->report,scope,name,0))
        return name;
    for (size_t i = 0; generics && i < generics->itemCount; ++i) {
        RangeNode *written = generics->items[i]->a;
        const char *foreign = written && written->kind == RangeNodeName
            ? faceForeign(typer,scope,written->name,written->generics,written->flags) : NULL;
        if (foreign) return foreign;
    }
    RangeNode *result = generics && same(generics->name,"functionType") ? generics->a : NULL;
    return result ? faceForeign(typer,scope,result->name,result->generics,result->flags) : NULL;
}

static const char *faceMemberForeign(Typer *typer, RangeNode *face, RangeNode *member)
{
    SourceScope faceScope = {.owner=face}, scope = {.owner=member,.parent=&faceScope};
    const char *foreign = NULL;
    if (member->kind == RangeNodeFunction) {
        for (size_t i = 0; !foreign && i < member->itemCount; ++i) {
            RangeNode *written = member->items[i]->b;
            if (written) foreign = faceForeign(typer,&scope,written->name,written->generics,member->items[i]->flags);
        }
        if (!foreign && member->b) foreign = faceForeign(typer,&scope,member->b->name,member->b->generics,member->b->flags);
        return foreign;
    }
    if (member->typeName) return faceForeign(typer,&faceScope,member->typeName,member->generics,member->flags);
    // `let storage: bits` copies a value the face would have to name.
    RangeNode *rhs = rangeNodeRHS(member);
    if (rhs && rhs->kind == RangeNodeName && !sourceLookup(typer->report,&faceScope,rhs->name,0)) return rhs->name;
    return NULL;
}

/* `#width` or `#target.members`, as written. */
static void spliceText(char *out, size_t size, const RangeNode *splice)
{
    if (splice->kind == RangeNodeEnvironment) snprintf(out,size,"#%s",splice->name);
    else if (splice->kind == RangeNodeMemberAccess && splice->a && splice->a->kind == RangeNodeEnvironment)
        snprintf(out,size,"#%s.%s",splice->a->name,splice->name);
    else snprintf(out,size,"a value of the macro");
}

/* Two members with one signature: the same kind, name, labels, and written
 * types, each written with the face's own name for T. */
static int sameSignature(RangeNode *x, RangeNode *y)
{
    if (x->kind != y->kind || !same(x->name,y->name)) return 0;
    if (x->kind != RangeNodeFunction)
        return same(x->typeName ? x->typeName : "",y->typeName ? y->typeName : "") && x->flags == y->flags
            && sameTypeSyntax(x->generics,y->generics) && (x->typeName || sameTypeSyntax(rangeNodeRHS(x),rangeNodeRHS(y)));
    if (x->itemCount != y->itemCount || !sameTypeSyntax(x->b,y->b)
        || (x->generics ? x->generics->itemCount : 0) != (y->generics ? y->generics->itemCount : 0)) return 0;
    for (size_t i = 0; i < x->itemCount; ++i)
        if (!same(x->items[i]->name,y->items[i]->name) || !sameInputLabel(x->items[i],y->items[i]) || x->items[i]->flags != y->items[i]->flags
            || !sameTypeSyntax(x->items[i]->b,y->items[i]->b)) return 0;
    return 1;
}

static int holdsSignature(const RangeNode *members, RangeNode *member)
{
    for (size_t i = 0; members && i < members->itemCount; ++i) if (sameSignature(members->items[i],member)) return 1;
    return 0;
}

/* Members of both faces, one of each signature (`&`), or only those whose
 * signature both have (`|`). */
static RangeNode *joinFaces(Typer *typer, RangeNode *left, RangeNode *right, int shared)
{
    if (!left || !right) return shared ? NULL : left ? left : right;
    RangeNode *joined = rangeNodeCreate(typer->report->arena,RangeNodeBlock,left->path,left->line,left->column);
    for (size_t i = 0; i < left->itemCount; ++i)
        if (!shared || holdsSignature(right,left->items[i])) rangeNodeAppend(typer->report->arena,joined,left->items[i]);
    for (size_t i = 0; !shared && i < right->itemCount; ++i)
        if (!holdsSignature(left,right->items[i])) rangeNodeAppend(typer->report->arena,joined,right->items[i]);
    return joined;
}

/* One macro's face for a target named `name`: the members its body's
 * #graph statements emit into the target, in order, without their bodies.
 * NULL, reported at `at`, when it cannot be a constraint. */
static RangeNode *macroFace(Typer *typer, RangeNode *macro, const char *name, RangeNode *at, unsigned depth)
{
    RangeArena *arena = typer->report->arena;
    Resolver *vm = typer->vm;
    for (size_t i = 0; macro->a && i < macro->a->itemCount; ++i) {
        RangeNode *statement = macro->a->items[i];
        RangeNode *emission = statement->kind == RangeNodeExpressionStatement ? statement->a : NULL;
        RangeNode *splice = emission && emission->kind == RangeNodeEmission ? faceSplice(emission->b) : NULL;
        if (!splice) continue;
        char written[160]; spliceText(written,sizeof(written),splice);
        sourceDiagnostic(typer->report,at,0,"type","@%s cannot be a constraint: a #graph block it always emits splices %s, "
                         "which depends on the target",macro->name,written);
        return NULL;
    }
    // The blocks run as they do for a target, one named for what the face stands for.
    RangeNode *target = rangeNodeCreate(arena,RangeNodeConstruct,at->path,at->line,at->column);
    target->name = name;
    RangeNode *attribute = rangeNodeCreate(arena,RangeNodeAttribute,at->path,at->line,at->column);
    attribute->name = macro->name;
    attribute->resolvedDeclaration = macro;
    RangeMacroApplication *app = rangeArenaAllocate(arena,sizeof(*app));
    *app = (RangeMacroApplication){.declaration=macro,.target=target,.attribute=attribute};
    attribute->macroApplication = app;
    RangeNode *outer = vm->emitted, *emitted = rangeNodeCreate(arena,RangeNodeBlock,at->path,at->line,at->column);
    vm->emitted = emitted;
    jmp_buf failure;
    memcpy(failure,vm->failure,sizeof(failure));
    int ran = setjmp(vm->failure) == 0 && evalApplication(vm,app,1);
    memcpy(vm->failure,failure,sizeof(failure));
    vm->emitted = outer;
    if (!ran) {
        sourceDiagnostic(typer->report,at,0,"type","@%s cannot be a constraint: its #graph blocks do not emit: %s",macro->name,vm->error);
        return NULL;
    }
    RangeNode *members = rangeNodeCreate(arena,RangeNodeBlock,at->path,at->line,at->column);
    for (size_t i = 0; i < emitted->itemCount; ++i) {
        RangeNode *extension = emitted->items[i];
        // A line of the #graph lands in the target, so the face has it.
        if (extension->kind != RangeNodeExtension) {
            if (extension->kind == RangeNodeFunction) { extension->a = NULL; extension->typeName = name; }
            rangeNodeAppend(arena,members,extension);
            continue;
        }
        if (!extension->a || !same(extension->a->name,name)) continue;
        for (size_t j = 0; j < extension->itemCount; ++j) {
            RangeNode *member = extension->items[j];
            if (member->kind == RangeNodeFunction) { member->a = NULL; member->typeName = name; }
            rangeNodeAppend(arena,members,member);
        }
        // A macro the extension applies adds its own face.
        for (size_t j = 0; extension->c && j < extension->c->itemCount; ++j) {
            RangeNode *applied = rangeNodeCreate(arena,RangeNodeName,extension->c->items[j]->path,
                                                 extension->c->items[j]->line,extension->c->items[j]->column);
            applied->name = extension->c->items[j]->name;
            applied->flags = RangeFlagMacroType;
            members = joinFaces(typer,members,faceMembers(typer,applied,name,at,depth + 1),0);
        }
    }
    return members;
}

/* A type written again as a reference, in one spelling for each type:
 * `self` as `name`, and a type whose generics hold their defaults as its
 * bare name. NULL for one a reference cannot name. */
static RangeNode *writtenType(Typer *typer, RangeNode *type, RangeNode *self, const char *name, RangeNode *at)
{
    if (!type) return NULL;
    RangeArena *arena = typer->report->arena;
    RangeNode *written = rangeNodeCreate(arena,RangeNodeName,at->path,at->line,at->column);
    if (type == self) { written->name = name; return written; }
    if (type->kind != RangeNodeSpecialization && type->kind != RangeNodeFunctionType) return NULL;
    RangeNode *parts = rangeNodeCreate(arena,RangeNodeBlock,at->path,at->line,at->column);
    if (type->kind == RangeNodeFunctionType) {
        written->name = "->";
        written->flags = RangeFlagFunction;
        written->generics = parts;
        parts->name = "functionType";
        for (size_t i = 0; i < type->itemCount; ++i) {
            RangeNode *part = rangeNodeCreate(arena,RangeNodeArgument,at->path,at->line,at->column);
            if (!(part->a = writtenType(typer,type->items[i],self,name,at))) return NULL;
            rangeNodeAppend(arena,parts,part);
        }
        return (parts->a = writtenType(typer,type->a,self,name,at)) ? written : NULL;
    }
    RangeNode *declaration = type->resolvedDeclaration;
    if ((declaration->kind != RangeNodeConstruct && declaration->kind != RangeNodeEnum) || declaration->shapedFrom || type->outer)
        return NULL;
    RangeNode *wrapped = optionalWrapped(typer,type,NULL);
    if (wrapped) {
        RangeNode *inner = writtenType(typer,wrapped,self,name,at);
        if (!inner || (inner->flags & (RangeFlagOptional | RangeFlagFunction))) return NULL;
        inner->flags |= RangeFlagOptional;
        return inner;
    }
    written->name = declaration->name;
    if (bareSpecialization(type)) return written;
    written->generics = parts;
    parts->name = "genericArguments";
    for (size_t i = 0; i < declaration->generics->itemCount; ++i) {
        RangeNode *generic = declaration->generics->items[i];
        RangeNode *part = rangeNodeCreate(arena,RangeNodeArgument,at->path,at->line,at->column);
        part->name = generic->name;
        part->a = generic->kind == RangeNodeTypeParameter ? writtenType(typer,type->values[i],self,name,at) : type->values[i];
        if (!part->a) return NULL;
        rangeNodeAppend(arena,parts,part);
    }
    return written;
}

enum { RangeWrittenTypeFlags = RangeFlagOptional | RangeFlagMacroType | RangeFlagFunction | RangeFlagMany };

/* A function of a declared type as a face named `name` holds it: its
 * signature without a body. NULL when a reference cannot write one of its
 * types, or it has type parameters of its own. */
static RangeNode *typeFaceFunction(Typer *typer, RangeNode *type, RangeNode *function, const char *name, RangeNode *at)
{
    if (function->generics) return NULL;
    RangeArena *arena = typer->report->arena;
    SourceScope ownerScope = {.owner=type->resolvedDeclaration}, scope = {.owner=function,.parent=&ownerScope};
    RangeNode *copy = rangeNodeCreate(arena,RangeNodeFunction,function->path,function->line,function->column);
    copy->name = function->name;
    copy->typeName = name;
    copy->flags = function->flags;
    RangeNode *key = typer->key;
    typer->key = NULL;
    int held = 1;
    for (size_t i = 0; held && i < function->itemCount; ++i) {
        RangeNode *from = function->items[i];
        RangeNode *parameter = rangeNodeCreate(arena,from->kind,from->path,from->line,from->column);
        parameter->name = from->name;
        parameter->label = from->label;
        parameter->b = from->b ? writtenType(typer,resolveTypeReference(typer,&scope,from->b->name,from->b->generics,from->flags,type,from->b),
                                             type,name,at) : NULL;
        if (!parameter->b) { held = 0; break; }
        parameter->flags = (from->flags & ~RangeWrittenTypeFlags) | parameter->b->flags;
        rangeNodeAppend(arena,copy,parameter);
    }
    if (held && function->b) {
        copy->b = writtenType(typer,resolveTypeReference(typer,&scope,function->b->name,function->b->generics,function->b->flags,type,function->b),
                              type,name,at);
        held = copy->b != NULL;
    }
    typer->key = key;
    return held ? copy : NULL;
}

/* A declared type's face named `name`: its members, each with its type
 * written, and its functions without their bodies. */
static RangeNode *typeFace(Typer *typer, RangeNode *type, const char *name, RangeNode *at)
{
    if (!type || type->kind != RangeNodeSpecialization) return NULL;
    RangeArena *arena = typer->report->arena;
    RangeNode *declaration = type->resolvedDeclaration, *members = rangeNodeCreate(arena,RangeNodeBlock,at->path,at->line,at->column);
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *item = declaration->items[i], *member = NULL;
        if (item->kind == RangeNodeFunction) member = typeFaceFunction(typer,type,item,name,at);
        else if (rangeNodeDeclaresValue(item->kind) && item->name && !(item->flags & RangeFlagMany)) {
            RangeNode *written = writtenType(typer,memberTypeIn(typer,type,item),type,name,at);
            if (!written) continue;
            member = rangeNodeCreate(arena,item->kind == RangeNodeState ? RangeNodeState : RangeNodeLet,item->path,item->line,item->column);
            member->name = item->name;
            member->label = item->label;
            member->typeName = written->name;
            member->generics = written->generics;
            member->flags = written->flags;
        }
        if (member) rangeNodeAppend(arena,members,member);
    }
    return members;
}

/* The members a constraint gives a face named `name`. */
static RangeNode *faceMembers(Typer *typer, RangeNode *constraint, const char *name, RangeNode *at, unsigned depth)
{
    if (depth > 16) {
        sourceDiagnostic(typer->report,at,0,"type","the face of this constraint applies macros more than 16 deep");
        return NULL;
    }
    if (!constraintAtom(constraint))
        return joinFaces(typer,faceMembers(typer,constraint->a,name,at,depth),faceMembers(typer,constraint->b,name,at,depth),
                         constraintJoin(constraint,"|"));
    if (!(constraint->flags & RangeFlagMacroType)) return typeFace(typer,found(NULL,constraint)->type,name,at);
    // A macro declared for several target kinds has what each of them gives.
    RangeNode *members = NULL;
    int first = 1;
    RangeNodes named = rangeGraphNamed(typer->report->units,typer->report->count,constraint->name);
    for (size_t i = 0; i < named.count; ++i) {
        RangeNode *macro = named.items[i];
        if (macro->kind != RangeNodeMacro) continue;
        RangeNode *face = macroFace(typer,macro,name,at,depth);
        members = first ? face : joinFaces(typer,members,face,1);
        first = 0;
    }
    return members; /* an undeclared macro is reported already */
}

/* The face of a type parameter: a construct named for it, holding what its
 * constraint gives; only the built-in `=` for one without a constraint. */
static RangeNode *faceOf(Typer *typer, RangeNode *generic)
{
    for (size_t i = 0; i < typer->faces->itemCount; ++i)
        if (typer->faces->items[i]->owner == generic) return typer->faces->items[i];
    RangeArena *arena = typer->report->arena;
    RangeNode *face = rangeNodeCreate(arena,RangeNodeConstruct,generic->path,generic->line,generic->column);
    face->name = generic->name;
    face->owner = generic;
    face->found |= RangeFlagFace;
    rangeNodeAppend(arena,typer->faces,face);
    RangeNode *members = generic->a ? faceMembers(typer,generic->a,generic->name,generic->a,0) : NULL;
    for (size_t i = 0; members && i < members->itemCount; ++i) {
        RangeNode *member = members->items[i];
        if (member->kind == RangeNodeFunction) member->owner = face;
        rangeNodeAppend(arena,face,member);
        resolveLiteralDefaults(typer->vm,member);
    }
    // Every name a member's signature mentions is T, another member, or the
    // program's own; a member naming anything else is not kept, and the
    // first one is reported.
    size_t kept = 0;
    int reported = 0;
    for (size_t i = 0; i < face->itemCount; ++i) {
        RangeNode *member = face->items[i];
        const char *foreign = faceMemberForeign(typer,face,member);
        if (!foreign) { face->items[kept++] = member; continue; }
        if (member->emittedBy && !reported++) sourceDiagnostic(typer->report,generic->a,0,"type","@%s cannot be a constraint: its '%s' names %s, "
                                          "which each target declares for itself",member->emittedBy->name,member->name,foreign);
    }
    face->itemCount = kept;
    return face;
}

/* Why a face lacks a member, for an error on a value of `type`; empty for
 * any other type. */
static void faceReason(char *out, size_t size, const RangeNode *type)
{
    *out = 0;
    if (!type || type->kind != RangeNodeSpecialization || !faceDeclaration(type->resolvedDeclaration)) return;
    RangeNode *generic = type->resolvedDeclaration->owner;
    if (!generic->a) { snprintf(out,size,": %s has no constraint, so it has only the built-in '='",generic->name); return; }
    char written[160]; describeConstraint(written,sizeof(written),generic->a,0);
    snprintf(out,size,": its constraint %s does not give it",written);
}

/* Whether every type a constraint admits is written with this literal
 * rule's literals: `&` when either side's is, `|` when both sides' are. */
static int constraintLiteral(const RangeNode *constraint, const RangeNode *rule)
{
    if (constraintJoin(constraint,"&")) return constraintLiteral(constraint->a,rule) || constraintLiteral(constraint->b,rule);
    if (constraintJoin(constraint,"|")) return constraintLiteral(constraint->a,rule) && constraintLiteral(constraint->b,rule);
    if (constraint->flags & RangeFlagMacroType) return same(constraint->name,rule->name);
    const RangeNode *type = found(NULL,(RangeNode *)constraint)->type;
    return type && type->kind == RangeNodeSpecialization && appliesNamed(type->resolvedDeclaration,rule->name);
}

/* Whether a literal its rule selects is a value of `type`, a face. */
static int faceLiteral(const RangeNode *type, const RangeNode *rule)
{
    if (!type || type->kind != RangeNodeSpecialization || !faceDeclaration(type->resolvedDeclaration) || !rule) return 0;
    const RangeNode *constraint = type->resolvedDeclaration->owner->a;
    return constraint && constraintLiteral(constraint,rule);
}

int faceDeclaration(const RangeNode *declaration)
{
    return declaration && declaration->kind == RangeNodeConstruct && (declaration->found & RangeFlagFace);
}

/* A type only a body checked once meets: a face, a type made with one, or
 * a specialization whose value generic is not known there. */
int abstractType(const RangeNode *type)
{
    if (!type) return 0;
    if (type->kind == RangeNodeFunctionType) {
        for (size_t i = 0; i < type->itemCount; ++i) if (abstractType(type->items[i])) return 1;
        return abstractType(type->a);
    }
    if (type->kind != RangeNodeSpecialization) return 0;
    if (faceDeclaration(type->resolvedDeclaration) || abstractType(type->outer)) return 1;
    RangeNode *declared = type->resolvedDeclaration->generics;
    for (size_t i = 0; declared && type->values && i < declared->itemCount; ++i)
        if (!type->values[i] || (declared->items[i]->kind == RangeNodeTypeParameter && abstractType(type->values[i]))) return 1;
    return 0;
}

/* A generic declaration's own values for its body checked once: each type
 * parameter its face, each value generic unknown. */
static RangeNode **onceValues(Typer *typer, RangeNode *declaration)
{
    RangeNode **values = genericValues(typer->report->arena,declaration);
    for (size_t i = 0; values && i < declaration->generics->itemCount; ++i)
        if (declaration->generics->items[i]->kind == RangeNodeTypeParameter) {
            resolveConstraint(typer,declaration,declaration->generics->items[i]->a);
            values[i] = ownSpecialization(typer,faceOf(typer,declaration->generics->items[i]));
        }
    return values;
}

/* The specialization a generic construct's or enum's bodies are checked
 * once in. Laws run per use, so it runs none. */
static RangeNode *onceSpecialization(Typer *typer, RangeNode *declaration)
{
    int created = 0;
    RangeNode *specialization = internSpecialization(typer,declaration,onceValues(typer,declaration),NULL,declaration,&created);
    specialization->found |= RangeFlagChecked | RangeFlagOnce;
    return specialization;
}

/* ---- checked once ----
 * One rule for every generic body: it is checked once, with each type
 * parameter its face, against the constraints it writes, whether or not
 * anything uses it. A use still types it again for its own types, which
 * code generation needs; a body that failed its check is not typed again,
 * so its errors are reported once, in its own terms. */

static int genericBody(const RangeNode *function)
{
    const RangeNode *owner = function->owner;
    return genericTemplate(function) || (owner && owner->generics && owner->generics->itemCount);
}

/* Check a generic function's or a generic declaration's method's body once;
 * whether it typed. */
static int checkOnce(Typer *typer, RangeNode *function)
{
    RangeNode *owner = function->owner;
    if (!genericBody(function)) return 1;
    TyperContext outer = typerTop(typer);
    size_t errors = typer->report->errors;
    RangeNode *receiver = !owner ? NULL : owner->generics && owner->generics->itemCount
        ? onceSpecialization(typer,owner) : ownSpecialization(typer,owner);
    RangeNode *key;
    if (genericTemplate(function)) {
        int created = 0;
        key = internSpecialization(typer,function,onceValues(typer,function),receiver,function,&created);
        key->found |= RangeFlagOnce;
        if (created) {
            SourceScope ownerScope = {.owner=owner}, scope = {.owner=function,.parent=owner ? &ownerScope : NULL};
            RangeNode **types = genericValues(typer->report->arena,function);
            for (size_t i = 0; i < function->generics->itemCount; ++i)
                if (function->generics->items[i]->kind != RangeNodeTypeParameter)
                    types[i] = declaredTypeIn(typer,&scope,function->generics->items[i],receiver);
            typeInstance(typer,key,function,types,receiver);
        }
    } else key = typeOnDemand(typer,function,receiver);
    if (typer->report->errors != errors) {
        typer->key = key;
        finding(typer,function)->found |= RangeFlagInvalid;
    }
    int typed = !(found(key,function)->found & RangeFlagInvalid);
    typerRestore(typer,outer);
    return typed;
}

/* A declaration's generic bodies: its generic methods, and every method of
 * a generic declaration. */
static void checkBodiesOnce(Typer *typer, RangeNode *declaration)
{
    for (size_t i = 0; i < declaration->itemCount; ++i)
        if (declaration->items[i]->kind == RangeNodeFunction && genericBody(declaration->items[i]))
            (void)checkOnce(typer,declaration->items[i]);
}

/* ---- @narrows ----
 * `@narrows(to: Kept) let where: (Element) -> Bool`: at each call, Kept is
 * what a true result of the closure written there narrows the closure's
 * parameter to, or that parameter's type when it narrows nothing or the
 * argument is not a closure written there. C checks the application once,
 * where it is applied; typing reads its argument, the TypeParameter. */

/* The type parameter of its own function a parameter's @narrows names, once
 * the application has run; NULL when it applies none. *pending is set when
 * it applies one that has not run yet. */
static RangeNode *narrowsGeneric(const RangeNode *parameter, int *pending)
{
    if (pending) *pending = 0;
    for (size_t i = 0; parameter && parameter->kind == RangeNodeParameter && parameter->c && i < parameter->c->itemCount; ++i) {
        RangeMacroApplication *app = parameter->c->items[i]->macroApplication;
        if (!app || !isBuiltin(app->declaration,BuiltinNarrows)) continue;
        RangeNode *named = app->arguments && app->arguments[0].kind == ValueDeclaration ? app->arguments[0].node : NULL;
        for (size_t k = 0; named && parameter->owner && parameter->owner->generics && k < parameter->owner->generics->itemCount; ++k)
            if (parameter->owner->generics->items[k] == named) return named;
        if (pending && !app->applied) *pending = 1;
    }
    return NULL;
}

/* @narrows(to: Kept) where it is applied: Kept is a type parameter of the
 * parameter's own function, and the parameter takes a closure of one
 * argument returning Bool. */
void checkNarrows(Typer *typer, RangeMacroApplication *app)
{
    Resolver *vm = typer->vm;
    RangeNode *parameter = app->target, *function = parameter->owner, *argument = app->attribute->items[0];
    if (!narrowsGeneric(parameter,NULL)) {
        const RangeValue *to = app->arguments ? &app->arguments[0] : NULL;
        fail(vm,argument,"@narrows(to:) names a type parameter of '%s' itself, which each call fills; %s is not one",
             function ? function->name : "its function",
             to && to->kind == ValueDeclaration && to->node->name ? to->node->name : "this");
    }
    RangeNode *written = parameter->b, *result = NULL;
    if (written && (written->flags & RangeFlagFunction) && written->generics && written->generics->itemCount == 1 && written->generics->a) {
        RangeNode *returns = written->generics->a;
        SourceScope scopes[33], scope = {.owner=function,.parent=enclosingScope(typer,function,scopes)};
        TyperContext outer = typerTop(typer);
        result = resolveTypeReference(typer,&scope,returns->name,returns->generics,returns->flags,NULL,returns);
        typerRestore(typer,outer);
    }
    if (!result || result != typer->booleanType)
        fail(vm,app->attribute,"@narrows applies to a parameter that takes a closure of one argument returning Bool, as in "
             "(Element) -> Bool; '%s' of '%s' does not",parameter->name,function->name);
}

/* At a call, the type parameter a parameter's @narrows names: what the
 * closure just typed for it narrows its parameter to, else that
 * parameter's type. Whether the call can go on. */
static int fillNarrowed(Typer *typer, RangeNode *function, RangeNode *parameter, RangeNode *value, RangeNode *want, RangeNode **bound)
{
    int pending = 0;
    RangeNode *named = narrowsGeneric(parameter,&pending);
    if (pending) {
        typeError(typer,value,"'%s' of '%s' applies @narrows, which has not run where this call is typed at macro time; "
                  "typing such a call before it runs is not implemented",parameter->name,function->name);
        return 0;
    }
    if (!named || !isFunctionType(want) || want->itemCount != 1) return 1;
    RangeNode *kept = value->kind == RangeNodeClosure && typer->kept ? typer->kept : want->items[0];
    size_t k = typeParameterIndex(function,named->name);
    if (k == SIZE_MAX) return 1;
    if (bound[k] && bound[k] != kept) {
        char first[160], second[160];
        describeType(first,sizeof(first),kept); describeType(second,sizeof(second),bound[k]);
        typeError(typer,value,"type parameter %s of '%s' is %s, what a true result of '%s' narrows its argument to; it cannot also be %s",
                  named->name,function->name,first,parameter->name,second);
        return 0;
    }
    bound[k] = kept;
    return 1;
}

/* ---- filled lets ----
 * A call fills a function's top lines in their order: each argument the
 * next open slot, or the filled let its label names, `let greeting: "hi "`,
 * which it replaces; a let left out keeps its value. The arguments for open
 * slots go into `slots`, in order; returns how many. A label naming a state
 * or derived line, and an argument out of the order of the lines, are
 * reported here. */
static size_t slotArguments(Typer *typer, RangeNode *call, RangeNode *callable, RangeNode **slots)
{
    size_t count = 0;
    if (callable->kind != RangeNodeFunction) {
        for (size_t i = 0; i < call->itemCount; ++i) slots[count++] = call->items[i];
        return count;
    }
    RangeNode **inputs = rangeArenaAllocate(typer->report->arena,(call->itemCount ? call->itemCount : 1) * sizeof(*inputs));
    callInputs(callable,call,inputs);
    const RangeNode *last = NULL;
    int ordered = 1, lets = 0;
    for (size_t i = 0; callable->a && i < callable->a->itemCount && !lets; ++i) lets = filledLet(callable,callable->a->items[i]);
    for (size_t i = 0; i < call->itemCount; ++i) {
        RangeNode *argument = call->items[i], *input = inputs[i];
        int named = !argument->name || labelledInput(callable,argument->name);
        if (lets && !named) {
            RangeNode *inside = functionLine(callable,argument->name);
            for (size_t j = 0; !inside && j < callable->itemCount; ++j)
                if (same(callable->items[j]->name,argument->name)) inside = callable->items[j];
            if (inside) refuseLabel(typer,argument,i,callable->name,inside);
            else typeError(typer,argument,"'%s' has no open slot or let named '%s'",callable->name,argument->name);
            continue;
        }
        if (input && input->kind != RangeNodeParameter && input->kind != RangeNodeLet) {
            typeError(typer,argument,"'%s' is a %s of '%s'; a call fills an open slot or replaces a let",input->name,
                      input->kind == RangeNodeState ? "state" : input->kind == RangeNodeDerived ? "derived value" : "binding",callable->name);
            continue;
        }
        if (input && input->kind == RangeNodeLet) {
            if (filledIndex(callable,input) >= 64)
                sourceDiagnostic(typer->report,argument,0,"not-implemented","replacing a let after the 64th filled let of '%s' is not implemented",
                                 callable->name);
        } else {
            slots[count++] = argument;
            if (!input || !argumentFits(argument,callable,count - 1)) continue; /* reported with the open slots */
        }
        if (last && ordered && !lineBefore(last,input)) {
            typeError(typer,argument,"argument '%s' of '%s' is out of order: arguments follow the order of the lines of its body",
                      calledName(input),callable->name);
            ordered = 0;
        }
        last = input;
        listMeaning(typer->report,argument,argument->name,input);
    }
    return count;
}

/* The arguments of a call that replace filled lets, each typed as the
 * let's value is, under the key the callee's body is typed under. */
static void typeFilledLets(Typer *typer, SourceScope *scope, RangeNode *call, RangeNode *function, RangeNode *key, RangeNode *context)
{
    if (!call->itemCount) return;
    RangeNode **inputs = rangeArenaAllocate(typer->report->arena,call->itemCount * sizeof(*inputs));
    callInputs(function,call,inputs);
    for (size_t i = 0; i < call->itemCount; ++i) {
        RangeNode *argument = call->items[i], *let = inputs[i];
        if (!filledLet(function,let)) continue;
        RangeNode *expected = found(key,let)->type;
        if (argument->a && argument->a->kind == RangeNodeBindingArgument) {
            (void)typeOf(typer,scope,argument->a->a,NULL,context);
            const char *place = placeText(typer,argument->a->a);
            typeError(typer,argument,"$%s passes a state to a binding; '%s' is not a binding",place ? place : "",calledName(let));
            continue;
        }
        RangeNode *actual = typeOf(typer,scope,argument->a,expected,context);
        char what[200];
        snprintf(what,sizeof(what),"argument '%s' of '%s'",calledName(let),function->name);
        coerce(typer,argument->a,expected,actual,what);
    }
}

/* A call of a generic function: infer its type arguments, then call the
 * specialization for them. Arguments are typed once each: those whose parameter
 * names no type parameter first, with that parameter's type; then the others
 * that need no context; then the expected result; then the rest, such as
 * literals, with whatever the earlier ones bound. */
static RangeNode *typeGenericCall(Typer *typer, SourceScope *scope, RangeNode *call, RangeNode *function,
                                  RangeNode *expected, RangeNode *context, RangeNode *receiver)
{
    RangeNode *callee = call->a;
    size_t count = typeParameterCount(function), conflict = SIZE_MAX;
    RangeNode **bound = rangeArenaAllocate(typer->report->arena,(count ? count : 1) * sizeof(*bound));
    memset(bound,0,(count ? count : 1) * sizeof(*bound));
    RangeNode **arguments = rangeArenaAllocate(typer->report->arena,(call->itemCount ? call->itemCount : 1) * sizeof(*arguments));
    size_t supplied = slotArguments(typer,call,function,arguments);
    if (supplied != function->itemCount)
        typeError(typer,call,"'%s' takes %zu arguments; %zu supplied",function->name,function->itemCount,supplied);
    size_t n = supplied < function->itemCount ? supplied : function->itemCount;
    for (size_t i = 0; i < n; ++i)
        if (callee->name && !argumentFits(arguments[i],function,i))
            refuseLabel(typer,arguments[i],i,function->name,function->items[i]);
    // Value generics: written by label, or their defaults.
    size_t valueCount = valueGenericCount(function);
    RangeNode **values = rangeArenaAllocate(typer->report->arena,(valueCount ? valueCount : 1) * sizeof(*values));
    RangeNode **types = rangeArenaAllocate(typer->report->arena,(valueCount ? valueCount : 1) * sizeof(*types));
    memset(values,0,(valueCount ? valueCount : 1) * sizeof(*values));
    // Written type arguments: positional, or labeled by parameter name.
    size_t positional = 0;
    for (size_t i = 0; callee->generics && i < callee->generics->itemCount; ++i) {
        RangeNode *argument = callee->generics->items[i], *reference = argument->a;
        size_t value = argument->name ? valueGenericIndex(function,argument->name) : SIZE_MAX;
        if (value != SIZE_MAX) { values[value] = argument->a; continue; }
        size_t index = argument->name ? typeParameterIndex(function,argument->name) : positional++;
        if (index >= count) {
            if (argument->name) typeError(typer,argument,"'%s' has no generic '%s'",function->name,argument->name);
            else typeError(typer,argument,"'%s' takes %zu type argument%s",function->name,count,count == 1 ? "" : "s");
            return NULL;
        }
        if (!reference || reference->kind != RangeNodeName) { typeError(typer,argument,"type argument %s requires a type",typeParameterName(function,index)); return NULL; }
        bound[index] = resolveTypeReference(typer,scope,reference->name,reference->generics,reference->flags,context,reference);
        if (!bound[index]) return NULL;
    }
    // A method's signature also names its receiver's type parameters and types.
    SourceScope ownerScope = {.owner=receiver ? receiver->resolvedDeclaration : NULL};
    SourceScope declarationScope = {.owner=function,.parent=receiver ? &ownerScope : NULL};
    RangeNode **actual = rangeArenaAllocate(typer->report->arena,(n ? n : 1) * sizeof(*actual));
    int *done = rangeArenaAllocate(typer->report->arena,(n ? n : 1) * sizeof(*done));
    memset(done,0,(n ? n : 1) * sizeof(*done));
    // A closure for a generic function type is typed last, once the other
    // arguments have bound what its parameters need; its result binds the rest.
    for (int pass = 0; pass < 4; ++pass) {
        if (pass == 2 && expected && function->b)
            (void)unifyType(typer,function,function->b->name,function->b->generics,function->b->flags,expected,bound,&(size_t){0});
        for (size_t i = 0; i < n; ++i) {
            RangeNode *parameter = function->items[i], *value = arguments[i]->a;
            int generic = parameter->b && mentionsParameter(function,parameter->b->name,parameter->b->generics);
            int closure = (parameter->flags & RangeFlagFunction) != 0;
            if (done[i] || (pass == 0 && generic) || (pass == 1 && (!generic || contextual(value) || closure))
                || (pass == 2 && closure)) continue;
            RangeNode *want = !generic ? declaredTypeIn(typer,&declarationScope,parameter,receiver)
                : boundType(typer,function,parameter->b->name,parameter->b->generics,parameter->flags,bound,parameter->b,receiver);
            if (closure && !want) {
                typeError(typer,value,"the parameter types of this closure for '%s' are not known: write the generic arguments, as in %s<…>(…)",
                          function->name,function->name);
                return NULL;
            }
            RangeNode *site = typer->closureSite;
            typer->closureSite = isFunctionType(want) ? value : NULL;
            typer->kept = NULL;
            if (!(parameter->flags & RangeFlagBinding)) actual[i] = typeOf(typer,scope,value,want,context);
            else if (value && value->kind == RangeNodeBindingArgument) {
                // `$amount` for a binding parameter: the state's type is the argument's.
                actual[i] = typeBindingArgument(typer,scope,value,NULL,"",context);
            } else {
                actual[i] = typeOf(typer,scope,value,want,context);
                typeError(typer,arguments[i],"'%s' is a binding; pass a state with $, as in $%s",calledName(parameter),
                          value && value->kind == RangeNodeName ? value->name : calledName(parameter));
            }
            typer->closureSite = site;
            done[i] = 1;
            if (!fillNarrowed(typer,function,parameter,value,want,bound)) return NULL;
            if (generic && !unifyType(typer,function,parameter->b->name,parameter->b->generics,parameter->flags,actual[i],bound,&conflict)) {
                char first[160], second[160];
                describeType(first,sizeof(first),bound[conflict]); describeType(second,sizeof(second),actual[i]);
                typeError(typer,value,"type parameter %s of '%s' is %s from an earlier argument, but argument '%s' is %s",
                          typeParameterName(function,conflict),function->name,first,calledName(parameter),second);
                return NULL;
            }
        }
    }
    for (size_t k = 0; k < count; ++k)
        if (!bound[k]) {
            typeError(typer,call,"cannot infer type parameter %s of '%s'; write it, as in %s<…>(…)",
                      typeParameterName(function,k),function->name,function->name);
            return NULL;
        }
    int admitted = 1;
    for (size_t i = 0, k = 0; i < function->generics->itemCount; ++i)
        if (function->generics->items[i]->kind == RangeNodeTypeParameter
            && !checkConstraint(typer,function,function->generics->items[i],bound[k++],call)) admitted = 0;
    if (!admitted) return NULL;
    // A value generic is a literal of its declared type, checked by that type's laws.
    for (size_t v = 0; v < valueCount; ++v) {
        RangeNode *generic = valueGeneric(function,v);
        RangeNode *want = declaredTypeIn(typer,&declarationScope,generic,receiver);
        if (!values[v] && generic->typeName) {
            typeError(typer,call,"'%s' requires generic %s; write it, as in %s<%s: …>(…)",function->name,generic->name,function->name,generic->name);
            return NULL;
        }
        if (!values[v]) values[v] = rangeNodeRHS(generic);
        if (floatGeneric(typer,generic,values[v])) return NULL;
        RangeNodeKind kind; long long integer; const char *text;
        // A qualified, payload-free case is also a constant. Check the
        // qualifier against the declared enum before treating it as one.
        RangeNode *owner = values[v] && values[v]->kind == RangeNodeMemberAccess
            ? typePath(typer->report,scope,values[v]->a) : NULL;
        RangeNode *entry = owner && owner->kind == RangeNodeEnum ? enumCase(owner,values[v]->name) : NULL;
        if ((!entry || entry->itemCount) && (!values[v] || !lawInputs(values[v],&kind,&integer,&text))) {
            typeError(typer,values[v] ? values[v] : call,"generic %s of '%s' requires a literal value",generic->name,function->name);
            return NULL;
        }
        char what[160]; snprintf(what,sizeof(what),"generic %s of '%s'",generic->name,function->name);
        types[v] = typeOf(typer,scope,values[v],want,context);
        expectType(typer,values[v],want,types[v],what);
        if (!types[v] || (want && types[v] != want)) return NULL;
        if (entry) {
            // Keep a typed constant independent of the caller's scope.
            // Equal cases then share the same specialization as literals.
            RangeNode *at = values[v];
            RangeNode *constant = rangeNodeCreate(typer->report->arena,RangeNodeCase,at->path,at->line,at->column);
            constant->name = entry->name;
            constant->resolvedDeclaration = entry;
            constant->type = types[v];
            values[v] = constant;
        }
    }
    // The specialization these make, within the receiver's: a method of
    // Box<T> is typed per specialization of Box, so its types are known.
    RangeNode **slots = genericValues(typer->report->arena,function), **slotTypes = genericValues(typer->report->arena,function);
    for (size_t i = 0, k = 0, v = 0; i < function->generics->itemCount; ++i) {
        if (function->generics->items[i]->kind == RangeNodeTypeParameter) slots[i] = bound[k++];
        else { slots[i] = values[v]; slotTypes[i] = types[v++]; }
    }
    RangeNode *specialization = instantiate(typer,function,slots,slotTypes,call,receiver);
    finding(typer,callee)->resolvedDeclaration = function;
    listMeaning(typer->report,callee,callee->name,function);
    finding(typer,callee)->specialization = specialization;
    for (size_t i = 0; i < n; ++i) {
        char what[160];
        snprintf(what,sizeof(what),"argument '%s' of '%s'",calledName(function->items[i]),function->name);
        // A binding is the state itself, so its type is the parameter's own: nothing is promoted.
        if (function->items[i]->flags & RangeFlagBinding)
            expectType(typer,arguments[i]->a,found(specialization,function->items[i])->type,actual[i],what);
        else coerce(typer,arguments[i]->a,found(specialization,function->items[i])->type,actual[i],what);
    }
    // A replaced let takes the type its value has in this specialization.
    typeFilledLets(typer,scope,call,function,specialization,context);
    return decidedResult(typer,function,specialization,call);
}

/* ---- closures ----
 * `{ x in body }` is an argument for a function-typed parameter, typed with
 * that parameter's type: its parameters take the type's parameter types, and
 * its body returns the type's result. A body that is one expression yields
 * it; otherwise `return` does, and returns from the closure only. A closure
 * whose result is a unit type such as Void yields no value. It sees the
 * names where it is written, and may change a `state` there: it runs while
 * the call it is passed to runs, never after. So a closure, and a parameter
 * holding one, is only called or passed on to a function-typed parameter. */

static void typeBlock(Typer *, SourceScope *, RangeNode *, RangeNode *, RangeNode *);
static int exits(Typer *, RangeNode *, RangeNode *, int);

/* The expression a closure body is: its one expression statement. */
static RangeNode *closureValue(RangeNode *closure)
{
    RangeNode *body = closure->a;
    if (!body || body->itemCount != 1 || body->items[0]->kind != RangeNodeExpressionStatement) return NULL;
    RangeNode *value = body->items[0]->a;
    return value && value->kind != RangeNodeAttribute ? value : NULL;
}

/* What a typed closure yields: its one expression, unless its result is a
 * unit type; otherwise its body runs and `return` gives the value. */
RangeNode *closureResult(Typer *typer, RangeNode *key, RangeNode *closure)
{
    RangeNode *value = closureValue(closure), *type = found(key,closure)->type;
    return value && !(isFunctionType(type) && unitType(typer,type->a)) ? value : NULL;
}

/* What a true result of a closure's one expression narrows its one
 * parameter to: the last narrowing typing it pushed, from `mark` on, of the
 * parameter itself; NULL when it narrows none. */
static RangeNode *closureKept(Typer *typer, RangeNode *closure, size_t mark)
{
    if (closure->itemCount != 1) return NULL;
    for (size_t i = typer->narrowedCount; i-- > mark;) {
        RangeNode *path = typer->narrowed[i].path;
        RangeFacts *facts = found(typer->key,path);
        if (path->kind == RangeNodeName && facts->resolvedDeclaration == closure->items[0] && !facts->narrowed)
            return typer->narrowed[i].type;
    }
    return NULL;
}

static RangeNode *typeClosure(Typer *typer, SourceScope *scope, RangeNode *closure, RangeNode *expected, RangeNode *context)
{
    char t[320]; describeType(t,sizeof(t),expected);
    if (closure->itemCount != expected->itemCount) {
        typeError(typer,closure,"this closure takes %zu parameter%s; %s takes %zu",closure->itemCount,
                  closure->itemCount == 1 ? "" : "s",t,expected->itemCount);
        return NULL;
    }
    for (size_t i = 0; i < closure->itemCount; ++i) {
        for (size_t j = 0; j < i; ++j)
            if (same(closure->items[j]->name,closure->items[i]->name))
                typeError(typer,closure->items[i],"'%s' names two parameters of this closure",closure->items[i]->name);
        finding(typer,closure->items[i])->type = expected->items[i];
    }
    SourceScope own = {.owner=closure,.parent=scope};
    RangeNode *result = expected->a, *value = closureValue(closure);
    int unit = unitType(typer,result);
    // `break` and `continue` do not leave the closure; `return` returns from it.
    int loops = typer->loops, inferring = typer->inferring;
    RangeNode *output = typer->output, *inferred = typer->inferred, *site = typer->closureSite;
    typer->loops = 0;
    typer->closures += 1;
    typer->closureSite = NULL;
    typer->output = result;
    typer->inferring = !result;
    typer->inferred = NULL;
    RangeNode *kept = NULL;
    if (value && !unit) {
        size_t mark = typer->narrowedCount;
        RangeNode *actual = typeOf(typer,&own,value,result,context);
        if (result) coerce(typer,value,result,actual,"the result of this closure");
        else result = actual;
        kept = closureKept(typer,closure,mark);
        typer->narrowedCount = mark;
    } else {
        typeBlock(typer,&own,closure->a,context,result);
        if (!result) result = typer->inferred;
        if (!result) typeError(typer,closure,"the result of this closure is not known: return a value, or make its body one expression");
        else if (!unit && !exits(typer,typer->key,closure->a,0))
            typeError(typer,closure,"this closure returns %s: return a value on every path, or make its body one expression",
                      (describeType(t,sizeof(t),result),t));
    }
    typer->loops = loops; typer->inferring = inferring; typer->closures -= 1;
    typer->output = output; typer->inferred = inferred; typer->closureSite = site;
    typer->kept = kept;
    if (!result) return NULL;
    RangeNode **parameters = rangeArenaAllocate(typer->report->arena,(expected->itemCount ? expected->itemCount : 1) * sizeof(*parameters));
    for (size_t i = 0; i < expected->itemCount; ++i) parameters[i] = expected->items[i];
    return functionType(typer,parameters,expected->itemCount,result,closure);
}

static int narrowablePath(RangeNode *, RangeNode *);
static void pushNarrowed(Typer *, RangeNode *, RangeNode *, RangeNode *);

/* `where(element)`, where `where` applies @narrows(to: Kept): a true result
 * narrows its argument, a stable value, to Kept, the type the call of the
 * function filled it with, as `element = Apple` narrows it to the Apple it
 * holds. Checked once, Kept is its face. */
static void narrowCalled(Typer *typer, RangeNode *call, RangeNode *parameter)
{
    RangeNode *named = narrowsGeneric(parameter,NULL);
    if (!named || call->itemCount != 1) return;
    RangeNode *path = call->items[0]->a, *from = found(typer->key,path)->type, **slot = genericSlot(typer->key,named);
    RangeNode *kept = slot ? *slot : NULL;
    if (!kept || !from || kept == from || !narrowablePath(typer->key,path)) return;
    RangeNode *entry = wrappingCase(typer,from,kept);
    // Reflected declarations are already the value, not a case with a payload.
    if (!entry && !abstractType(kept) && !converts(from,kept)) {
        char k[160], f[160]; describeType(k,sizeof(k),kept); describeType(f,sizeof(f),from);
        typeError(typer,path,"narrowing %s to %s, what '%s' narrows it to, is not implemented: %s holds no case of it",f,k,parameter->name,f);
        return;
    }
    pushNarrowed(typer,path,entry,kept);
}

/* Whether an expression is a call that narrows its argument: its narrowing
 * holds beyond it as a case test's does. */
static int narrowingCall(Typer *typer, RangeNode *expr)
{
    if (expr->kind != RangeNodeCall || !expr->a || expr->a->kind != RangeNodeName) return 0;
    RangeNode *callee = found(typer->key,expr->a)->resolvedDeclaration;
    return callee && callee->kind == RangeNodeParameter && narrowsGeneric(callee,NULL);
}

/* A type test without a runtime case: a type parameter's face or the
 * grammar declaration of a reflected value. */
static int directTypeTest(Typer *typer, RangeNode *expr)
{
    if (expr->kind != RangeNodeBinary || !same(expr->name,"=") || !expr->b) return 0;
    RangeNode *resolved = found(typer->key,expr)->resolvedDeclaration;
    return (resolved && resolved->kind == RangeNodeConstruct)
        || faceDeclaration(found(typer->key,expr->b)->resolvedDeclaration);
}

/* `where(element)`: a call of the closure a parameter holds, with one
 * unlabeled argument per parameter of its type. */
static RangeNode *typeClosureCall(Typer *typer, SourceScope *scope, RangeNode *call, RangeNode *value, RangeNode *context)
{
    RangeNode *callee = call->a, *type = found(typer->key,value)->type;
    finding(typer,callee)->resolvedDeclaration = value;
    finding(typer,callee)->type = type;
    char t[320]; describeType(t,sizeof(t),type);
    if (callee->generics) typeError(typer,callee,"'%s' is a closure, %s; it takes no type arguments",callee->name,t);
    if (call->itemCount != type->itemCount)
        typeError(typer,call,"'%s' is %s: it takes %zu argument%s; %zu supplied",callee->name,t,type->itemCount,
                  type->itemCount == 1 ? "" : "s",call->itemCount);
    for (size_t i = 0; i < call->itemCount; ++i) {
        RangeNode *argument = call->items[i];
        if (argument->name)
            typeError(typer,argument,"a closure's arguments take no labels: write %s(…) with argument %zu unlabeled",callee->name,i + 1);
        RangeNode *expected = i < type->itemCount ? type->items[i] : NULL;
        RangeNode *actual = typeOf(typer,scope,argument->a,expected,context);
        char what[160]; snprintf(what,sizeof(what),"argument %zu of '%s'",i + 1,callee->name);
        coerce(typer,argument->a,expected,actual,what);
    }
    narrowCalled(typer,call,value);
    return type->a;
}

static void typePattern(Typer *, SourceScope *, RangeNode *, RangeNode *, RangeNode *);

/* A name bound on the right of `|` stands for the left side's: same type. */
static void typeSharedBindings(Typer *typer, RangeNode *pattern)
{
    if (!pattern) return;
    RangeNode *first = pattern->integer == RangePatternBind ? found(typer->key,pattern->a)->resolvedDeclaration : NULL;
    if (first) {
        RangeNode *left = found(typer->key,first)->type, *right = found(typer->key,pattern->a)->type;
        if (left && right && left != right) {
            char f[160], o[160]; describeType(f,sizeof(f),left); describeType(o,sizeof(o),right);
            typeError(typer,pattern->a,"both sides of '|' bind '%s' with one type; the left side binds %s, this side %s",
                      pattern->a->name,f,o);
        }
        return;
    }
    for (size_t i = 0; i < pattern->itemCount; ++i) typeSharedBindings(typer,pattern->items[i]->a);
}

/* ---- narrowing ----
 * A test of a stable optional value for its present case, with no pattern,
 * as in `manager = .present`, narrows the value: to the right of the test in
 * the same `&` chain, and in the arm's body or the loop's, the value is the
 * payload of the present case, read with no check. A stable value is a let,
 * a parameter, a #target value, or a member path of one; a state can
 * change and a call is computed again, so neither narrows. A test under `!`
 * or on one side of `|` narrows nothing beyond it, unless both sides of the
 * `|` narrow the same value. The optional is the enum applying @optional.
 * A test of a stable value of a macro's values for a type, `fruit = Apple`,
 * narrows it in the same way to the Apple its case holds. A value is
 * narrowed once: an optional @fruit narrowed to its @fruit is not narrowed
 * again to an Apple. A value known only at macro time is not narrowed:
 * typing does not know that it holds an optional. */

static int narrowablePath(RangeNode *key, RangeNode *path)
{
    if (!path || path->generics) return 0;
    if (path->kind == RangeNodeEnvironment) return 1;
    const RangeNode *declaration = found(key,path)->resolvedDeclaration;
    if (path->kind == RangeNodeMemberAccess)
        return declaration && rangeNodeDeclaresValue(declaration->kind) && declaration->kind != RangeNodeBinding
            && declaration->kind != RangeNodeDerived && narrowablePath(key,path->a);
    if (path->kind != RangeNodeName || (path->flags & RangeFlagImplicit) || !declaration) return 0;
    return declaration->kind == RangeNodeLet || (declaration->kind == RangeNodeParameter && !(declaration->flags & RangeFlagBinding));
}

/* Two narrowable paths read the same value: each step reads the same
 * declaration, narrowed alike. */
static int sameNarrowedPath(RangeNode *key, RangeNode *a, RangeNode *b)
{
    if (!a || !b || a->kind != b->kind) return 0;
    RangeFacts *x = found(key,a), *y = found(key,b);
    if (x->narrowed != y->narrowed) return 0;
    if (a->kind == RangeNodeName) return x->resolvedDeclaration && x->resolvedDeclaration == y->resolvedDeclaration;
    if (a->kind == RangeNodeEnvironment) return same(a->name,b->name);
    return a->kind == RangeNodeMemberAccess && x->resolvedDeclaration == y->resolvedDeclaration && sameNarrowedPath(key,a->a,b->a);
}

static void pushNarrowed(Typer *typer, RangeNode *path, RangeNode *entry, RangeNode *type)
{
    if (typer->narrowedCount == typer->narrowedCapacity) {
        typer->narrowedCapacity = typer->narrowedCapacity ? typer->narrowedCapacity * 2 : 16;
        void *grown = rangeArenaAllocate(typer->report->arena,typer->narrowedCapacity * sizeof(*typer->narrowed));
        if (typer->narrowedCount) memcpy(grown,typer->narrowed,typer->narrowedCount * sizeof(*typer->narrowed));
        typer->narrowed = grown;
    }
    typer->narrowed[typer->narrowedCount].path = path;
    typer->narrowed[typer->narrowedCount].entry = entry;
    typer->narrowed[typer->narrowedCount++].type = type;
}

/* A read of a narrowed value reads its payload: the present case it goes
 * through is recorded beside it, and its type is the payload's. */
static RangeNode *narrowedRead(Typer *typer, RangeNode *expr, RangeNode *type)
{
    if (!type || found(typer->key,expr)->lowered
        || (expr->kind != RangeNodeName && expr->kind != RangeNodeMemberAccess && expr->kind != RangeNodeEnvironment)) return type;
    for (size_t i = typer->narrowedCount; i-- > typer->narrowedFloor;) {
        if (!sameNarrowedPath(typer->key,typer->narrowed[i].path,expr)) continue;
        finding(typer,expr)->narrowed = typer->narrowed[i].entry;
        return finding(typer,expr)->type = typer->narrowed[i].type;
    }
    return type;
}

static RangeNode *typeOperator(Typer *, SourceScope *, RangeNode *, RangeNode *, RangeNode *, RangeNode *);
static RangeNode *typeFaceRead(Typer *, SourceScope *, RangeNode *, RangeNode *, RangeNode *, RangeNode *);

/* `a | b` narrows what both sides narrow; each side's narrowing holds
 * only within it. */
static RangeNode *typeEither(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *context)
{
    size_t mark = typer->narrowedCount;
    RangeNode *left = typeOf(typer,scope,expr->a,NULL,context);
    size_t leftCount = typer->narrowedCount - mark;
    RangeNode **paths = rangeArenaAllocate(typer->report->arena,(leftCount ? leftCount : 1) * sizeof(*paths));
    RangeNode **types = rangeArenaAllocate(typer->report->arena,(leftCount ? leftCount : 1) * sizeof(*types));
    for (size_t i = 0; i < leftCount; ++i) { paths[i] = typer->narrowed[mark + i].path; types[i] = typer->narrowed[mark + i].type; }
    typer->narrowedCount = mark;
    RangeNode *type = left ? typeOperator(typer,scope,expr,left,NULL,context) : (typeOf(typer,scope,expr->b,NULL,context), NULL);
    size_t end = typer->narrowedCount, kept = mark;
    // Both sides narrow a value alike only to one type: `fruit = Apple |
    // fruit = Banana` leaves it a @fruit.
    for (size_t i = mark; i < end; ++i) {
        int both = 0;
        for (size_t k = 0; k < leftCount && !both; ++k)
            both = types[k] == typer->narrowed[i].type && sameNarrowedPath(typer->key,paths[k],typer->narrowed[i].path);
        if (both) typer->narrowed[kept++] = typer->narrowed[i];
    }
    typer->narrowedCount = kept;
    return type;
}

static RangeNode *typeCaseTest(Typer *typer, SourceScope *scope, RangeNode *test, RangeNode *context)
{
    RangeNode *subject = test->a;
    size_t mark = typer->narrowedCount;
    RangeNode *type = typeOf(typer,scope,subject,NULL,context);
    if (!type) return NULL;
    typePattern(typer,scope,test->b,type,context);
    typeSharedBindings(typer,test->b);
    typer->narrowedCount = mark;
    RangeNode *present = NULL, *payload = optionalWrapped(typer,type,&present), *pattern = test->b;
    // A macro's values narrow to the type the tested case holds.
    if (macroUnion(type) && (present = found(typer->key,pattern)->resolvedDeclaration))
        payload = memberTypeIn(typer,type,present->items[0]);
    if (payload && found(typer->key,pattern)->resolvedDeclaration == present && narrowablePath(typer->key,subject)) {
        RangeNode *bound = pattern->itemCount == 1 ? pattern->items[0]->a : NULL;
        if (!(pattern->flags & RangeFlagApplication)) pushNarrowed(typer,subject,present,payload);
        else if (subject->kind == RangeNodeName && bound && bound->integer == RangePatternBind && same(bound->a->name,subject->name))
            typeError(typer,bound->a,"'%s' is already narrowed to the payload here; related: a test of an optional "
                      "value for its present case narrows that value",subject->name);
    }
    return finding(typer,test)->type = typer->booleanType;
}

/* The arguments of a call, or of a macro application, against the
 * parameters of `callable`, a function or a macro: one per parameter,
 * labeled with its name in order unless `labeled` is 0, each typed where it
 * is written and coerced to its parameter's type in `signature`. */
static void typeArguments(Typer *typer, SourceScope *scope, RangeNode *site, RangeNode *callable, int labeled,
                          SourceScope *signature, RangeNode *receiver, RangeNode *context)
{
    char name[160];
    snprintf(name,sizeof(name),"%s%s",callable->kind == RangeNodeMacro ? "@" : "",callable->name);
    RangeNode **arguments = rangeArenaAllocate(typer->report->arena,(site->itemCount ? site->itemCount : 1) * sizeof(*arguments));
    size_t supplied = slotArguments(typer,site,callable,arguments);
    if (supplied != callable->itemCount)
        typeError(typer,site,"'%s' takes %zu arguments; %zu supplied",name,callable->itemCount,supplied);
    // A replaced let is typed in the callee's body, typed first if it is not yet.
    if (supplied != site->itemCount && callable->kind == RangeNodeFunction)
        typeFilledLets(typer,scope,site,callable,typeOnDemand(typer,callable,receiver),context);
    for (size_t i = 0; i < supplied && i < callable->itemCount; ++i) {
        RangeNode *argument = arguments[i], *parameter = callable->items[i];
        if (labeled && !argumentFits(argument,callable,i))
            refuseLabel(typer,argument,i,name,parameter);
        RangeNode *expected = declaredTypeIn(typer,signature,parameter,receiver);
        if ((parameter->flags & RangeFlagBinding) && callable->kind == RangeNodeFunction) {
            // A binding parameter is given a state with $, never a value, as a binding member is.
            char what[200];
            snprintf(what,sizeof(what),"argument '%s' of '%s'",calledName(parameter),name);
            if (argument->a && argument->a->kind == RangeNodeBindingArgument) {
                (void)typeBindingArgument(typer,scope,argument->a,expected,what,context);
                continue;
            }
            (void)typeOf(typer,scope,argument->a,expected,context);
            typeError(typer,argument,"'%s' is a binding; pass a state with $, as in $%s",calledName(parameter),
                      argument->a && argument->a->kind == RangeNodeName ? argument->a->name : calledName(parameter));
            continue;
        }
        if (argument->a && argument->a->kind == RangeNodeBindingArgument) {
            // `$` passes a state to a binding; any other parameter takes a value.
            (void)typeOf(typer,scope,argument->a->a,NULL,context);
            const char *place = placeText(typer,argument->a->a);
            if (parameter->flags & RangeFlagBinding)
                sourceDiagnostic(typer->report,argument,0,"not-implemented","passing a state to a macro's binding parameter '%s' is not implemented",parameter->name);
            else typeError(typer,argument,"$%s passes a state to a binding; '%s' is not a binding",place ? place : "",calledName(parameter));
            continue;
        }
        RangeNode *closure = typer->closureSite;
        typer->closureSite = isFunctionType(expected) ? argument->a : NULL;
        RangeNode *actual = typeOf(typer,scope,argument->a,expected,context);
        typer->closureSite = closure;
        char what[200];
        snprintf(what,sizeof(what),"argument '%s' of '%s'",calledName(parameter),name);
        coerce(typer,argument->a,expected,actual,what);
    }
}

/* `.` reads a member, and a case is none. */
static void caseOffValue(Typer *typer, RangeNode *access, RangeNode *type)
{
    char t[160]; describeType(t,sizeof(t),type);
    typeError(typer,access,"%s has no member '%s'; '%s' is a case, tested with =",t,access->name,access->name);
}

/* A space: a construct with no stored members and no generics, such as
 * Math, whose functions a file that imports it calls by their own names. */
static int spaceMember(Typer *typer, RangeNode *owner, const char *name)
{
    if (owner->kind != RangeNodeConstruct || owner->generics || graphConstruct(typer,owner)) return 0;
    int found = 0;
    for (size_t i = 0; i < owner->itemCount; ++i) {
        RangeNode *item = owner->items[i];
        if (rangeNodeDeclaresValue(item->kind)) return 0;
        if (item->kind == RangeNodeFunction && item->name && !strcmp(item->name,name)) found = 1;
    }
    return found;
}

static RangeNode *typeCall(Typer *typer, SourceScope *scope, RangeNode *call, RangeNode *expected, RangeNode *context)
{
    RangeNode *callee = call->a, *function = NULL, *receiver = NULL, *space = NULL;
    if (!callee) return NULL;
    if (callee->kind == RangeNodeCase) {
        // `.value(number: 7)`: a case with its payload, of the enum the context expects.
        RangeNode *type = caseContext(typer,contextualEnum(typer,callee,expected),callee->name);
        RangeNode *entry = type ? namedCase(typer,type,callee->name,callee) : NULL;
        if (!entry) return NULL;
        if (!entry->itemCount) { typeError(typer,call,"case '%s' has no payload; write %s%s",entry->name,literalWord(callee) ? "" : ".",entry->name); return NULL; }
        finding(typer,callee)->resolvedDeclaration = entry;
        typePayload(typer,scope,call,type,entry,call->items,call->itemCount,context);
        return type;
    }
    if (callee->kind == RangeNodeMemberAccess && callee->name) {
        RangeNode *type = callee->a, *parameter = type && type->kind == RangeNodeName && !typer->macro && !typer->arguments
            ? sourceLookup(typer->report,scope,type->name,0) : NULL;
        // `T.made()`: the function of the type T stands for.
        if (parameter && parameter->kind == RangeNodeTypeParameter) {
            if (!(space = resolveTypeReference(typer,scope,type->name,type->generics,type->flags,context,type))) return NULL;
            finding(typer,type)->resolvedDeclaration = parameter;
        }
        RangeNode *optional = optionalPath(typer,scope,callee->a,context);
        RangeNode *owner = optional ? optional->resolvedDeclaration : typePath(typer->report,scope,callee->a);
        if (owner) {
            // `Outer.Inner(…)` constructs a nested type; `Tree.leaf(value: 1)` a case.
            RangeNode *nested = nestedDeclaration(owner,callee->name,strlen(callee->name));
            if (nested) {
                finding(typer,callee)->resolvedDeclaration = nested;
                return typeConstructionOf(typer,scope,call,specialize(typer,scope,nested,callee->generics,context,call),
                                          call->items,call->itemCount,context);
            }
            if (findFunction(owner,callee->name) && !enumCase(owner,callee->name) && !graphConstruct(typer,owner)) {
                // `Folder.home()`: a function that uses no value of its type, called through the type's name.
                space = optional ? optional : pathEnum(typer,scope,owner,callee->a,expected,context,callee);
                if (!space) return NULL;
                finding(typer,callee->a)->resolvedDeclaration = owner;
                owner = NULL;
            } else if (owner->kind != RangeNodeEnum) {
                typeError(typer,callee,"'%s' has no nested type or function '%s'",owner->name,callee->name);
                return NULL;
            }
        }
        if (owner) {
            RangeNode *type = optional ? optional : pathEnum(typer,scope,owner,callee->a,expected,context,callee);
            RangeNode *entry = type ? namedCase(typer,type,callee->name,callee) : NULL;
            if (!entry) return NULL;
            if (!entry->itemCount) { typeError(typer,call,"case '%s' has no payload; write %s.%s",entry->name,owner->name,entry->name); return NULL; }
            finding(typer,callee)->resolvedDeclaration = entry;
            typePayload(typer,scope,call,type,entry,call->items,call->itemCount,context);
            return type;
        }
    }
    if (space) {
        finding(typer,callee->a)->type = space;
        finding(typer,callee->a)->found |= RangeFlagTypeName;
    }
    if (callee->kind == RangeNodeName) {
        // `where(element)` calls the closure a function-typed parameter holds.
        RangeNode *value = sourceLookup(typer->report,scope,callee->name,0);
        if (value && (value->kind == RangeNodeParameter || rangeNodeDeclaresValue(value->kind)) && isFunctionType(found(typer->key,value)->type))
            return typeClosureCall(typer,scope,call,value,context);
        function = calledFunction(typer,typer->report,scope,NULL,NULL,context,callee->name,call,call);
        // An unspecialized call cannot supply a required value generic.
        // Keep the ordinary constructor available beside a generic factory.
        if (function && !function->owner && !callee->generics && function->generics) {
            for (size_t i = 0; i < function->generics->itemCount; ++i) {
                RangeNode *slot = function->generics->items[i];
                if (slot->kind != RangeNodeLet || !slot->typeName) continue;
                RangeNode *constructor = sourceLookup(typer->report,scope,callee->name,2);
                if (constructor && constructor->kind == RangeNodeConstruct && !constructor->generics) {
                    finding(typer,callee)->resolvedDeclaration = constructor;
                    return typeConstruction(typer,scope,call,callee->name,NULL,callee->flags,call->items,call->itemCount,context);
                }
                break;
            }
        }
        RangeNode *imported = function ? NULL : value ? value : importedFunction(typer->report,callee->path,callee->name);
        if (imported && imported->kind == RangeNodeFunction && imported->owner && spaceMember(typer,imported->owner,callee->name)) {
            // `clamp(…)` in a file that imports Math is `Math.clamp(…)`.
            RangeArena *arena = typer->report->arena;
            RangeNode *access = rangeNodeCreate(arena,RangeNodeMemberAccess,callee->path,callee->line,callee->column);
            access->a = rangeNodeCreate(arena,RangeNodeName,callee->path,callee->line,callee->column);
            access->a->name = imported->owner->name;
            access->name = callee->name;
            access->generics = callee->generics;
            RangeNode *spaced = rangeNodeCreate(arena,RangeNodeCall,call->path,call->line,call->column);
            spaced->a = access;
            for (size_t i = 0; i < call->itemCount; ++i) rangeNodeAppend(arena,spaced,call->items[i]);
            finding(typer,call)->lowered = spaced;
            return finding(typer,spaced)->type = typeCall(typer,scope,spaced,expected,context);
        }
        if (!function) {
            RangeNode *declaration = sourceLookup(typer->report,scope,callee->name,0);
            if (!declaration) declaration = sourceLookup(typer->report,scope,callee->name,2);
            if (declaration && (declaration->kind == RangeNodeConstruct || declaration->kind == RangeNodeEnum
                                || declaration->kind == RangeNodeTypeParameter)) {
                finding(typer,callee)->resolvedDeclaration = declaration;
                return typeConstruction(typer,scope,call,callee->name,callee->generics,callee->flags,call->items,call->itemCount,context);
            }
            if (declaration) typeError(typer,call,"'%s' is not a function",callee->name);
            return NULL; /* undeclared names are reported already */
        }
        if (genericTemplate(function)) return typeGenericCall(typer,scope,call,function,expected,context,function->typeName ? context : NULL);
        if (callee->generics) { typeError(typer,callee,"'%s' takes no type arguments",function->name); return NULL; }
        receiver = function->typeName ? context : NULL;
    } else if (callee->kind == RangeNodeMemberAccess) {
        receiver = space ? space : typeOf(typer,scope,callee->a,NULL,context);
        if (!receiver) return NULL;
        if (macroOperand(typer,receiver)) {
            // Which function this calls depends on the declaration the value
            // holds: its result is known at macro time.
            RangeNode *kinds[32];
            size_t count = isMacroType(receiver) ? macroKinds(typer,receiver,kinds,32) : 0, declaring = 0;
            for (size_t i = 0; i < count; ++i) declaring += findFunction(kinds[i],callee->name) != NULL;
            if (count && !declaring) {
                char type[160]; describeType(type,sizeof(type),receiver);
                typeError(typer,callee,"%s has no function '%s'",type,callee->name);
                return NULL;
            }
            for (size_t i = 0; i < call->itemCount; ++i) {
                RangeNode *argument = call->items[i]->a;
                if (argument && argument->kind == RangeNodeClosure)
                    typeError(typer,argument,"this closure's parameter types are not known: '%s' is called on a value known only at macro time",
                              callee->name);
                else if (argument) (void)typeOf(typer,scope,argument,NULL,context);
            }
            return typer->deferred;
        }
        if (macroUnion(receiver) && callee->name) return typeFaceRead(typer,scope,callee,call,receiver,context);
        // A member with no name is one `for … in` resolved by its @iteration role.
        function = callee->name ? calledFunction(typer,typer->report,scope,receiver->resolvedDeclaration,receiver,context,callee->name,call,call)
            : found(typer->key,callee)->resolvedDeclaration;
        if (!function && isEnum(receiver) && enumCase(receiver->resolvedDeclaration,callee->name)) { caseOffValue(typer,callee,receiver); return NULL; }
        if (!function) {
            char type[160], why[200]; describeType(type,sizeof(type),receiver); faceReason(why,sizeof(why),receiver);
            typeError(typer,callee,"%s has no function '%s'%s",type,callee->name,why);
            return NULL;
        }
        if (genericTemplate(function)) return typeGenericCall(typer,scope,call,function,expected,context,receiver);
    } else {
        typeError(typer,call,"call target is not a function");
        return NULL;
    }
    finding(typer,callee)->resolvedDeclaration = function;
    listMeaning(typer->report,callee,callee->name,function);
    // A method of a generic declaration runs in its receiver's specialization.
    if (keyOf(function->owner,receiver)) finding(typer,callee)->specialization = typeOnDemand(typer,function,receiver);
    // A method's signature names types in its owner, such as a nested enum.
    SourceScope ownerScope = {.owner=receiver && receiver->kind == RangeNodeSpecialization ? receiver->resolvedDeclaration : NULL};
    SourceScope functionScope = {.owner=function,.parent=ownerScope.owner ? &ownerScope : NULL};
    // A function chosen by its role, as `for … in` chooses its @iteration
    // function, takes its arguments in order, unlabeled.
    typeArguments(typer,scope,call,function,callee->name != NULL,&functionScope,receiver,context);
    return callResult(typer,&functionScope,function,receiver,call);
}

/* Syntax selects a declaration by its resolved role, never by source order. */
static RangeNode *constructApplying(Typer *typer, RangeBuiltin role, RangeNode *at, const char *requirement)
{
    RangeNode *selected = NULL;
    size_t found = 0;
    RangeNodes applying = rangeGraphApplying(typer->report->units,typer->report->count,builtinName(role));
    for (size_t i = 0; i < applying.count; ++i) {
        RangeNode *candidate = applying.items[i];
        if (candidate->kind != RangeNodeConstruct || !appliesBuiltin(candidate,role)) continue;
        if (role == BuiltinLiteral && !literalDefaultMarked(candidate)) continue;
        selected = candidate;
        ++found;
    }
    if (found == 1) return selected;
    sourceDiagnostic(typer->report,at,0,"undeclared","%s; found %zu",requirement,found);
    return NULL;
}

/* `a..<b` is sugar for the construct applying @interval, constructed with
 * lower: a and upper: b: that construction, typed, is what runs in its place. */
static RangeNode *typeInterval(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *context)
{
    RangeNode *interval = constructApplying(typer,BuiltinInterval,expr,"'..<' needs exactly one construct applying @interval");
    if (!interval) return NULL;
    RangeArena *arena = typer->report->arena;
    RangeNode *callee = rangeNodeCreate(arena,RangeNodeName,expr->path,expr->line,expr->column);
    callee->name = interval->name;
    callee->resolvedDeclaration = interval;
    RangeNode *call = rangeNodeCreate(arena,RangeNodeCall,expr->path,expr->line,expr->column);
    call->a = callee;
    static const char *const labels[] = {"lower","upper"};
    for (int side = 0; side < 2; ++side) {
        RangeNode *argument = rangeNodeCreate(arena,RangeNodeArgument,expr->path,expr->line,expr->column);
        argument->name = labels[side];
        argument->a = side ? expr->b : expr->a;
        rangeNodeAppend(arena,call,argument);
    }
    finding(typer,expr)->lowered = call;
    RangeNode *type = specialize(typer,scope,interval,NULL,context,expr);
    return call->type = typeConstructionOf(typer,scope,call,type,call->items,call->itemCount,context);
}

/* Whether a value takes its type from what stands around it, as a literal
 * does, and a list of them. */
static int takesType(const RangeNode *node)
{
    if (node->kind == RangeNodeUnary && same(node->name,"-") && node->a) node = node->a;
    if (node->kind != RangeNodeList) return contextual(node);
    for (size_t i = 0; i < node->itemCount; ++i) if (!takesType(node->items[i])) return 0;
    return 1;
}

typedef struct {
    Typer *typer;
    RangeMacroApplication *app;
    RangeNode *parts;
} PatternReader;

static int exactMark(RangeNode *part, const char *mark)
{
    return part && part->kind == RangeNodeString && part->itemCount == 1
        && (part->items[0]->flags & RangeFlagLiteral) && same(part->items[0]->name,mark);
}

long compilerMatchesMark(PatternReader *reader, long at, const char *mark)
{
    return (size_t)at < reader->parts->itemCount && exactMark(reader->parts->items[at],mark);
}

void compilerPatternError(PatternReader *reader, long at, const char *message)
{
    RangeNode *part = (size_t)at < reader->parts->itemCount ? reader->parts->items[at] : reader->parts;
    typeError(reader->typer,part,"@literal on %s: %s",reader->app->target->name,message);
}

long compilerCapture(PatternReader *reader, long at, const char *separator)
{
    RangeNode *part = reader->parts->items[at], *target = reader->app->target;
    RangeNode *captures = reader->app->captures;
    int repeated = part->kind == RangeNodeCall;
    if (repeated) {
        if (!*separator || part->a->kind != RangeNodeMemberAccess || !same(part->a->name,"separated")
            || part->itemCount != 1 || !same(part->items[0]->name,"by") || !exactMark(part->items[0]->a,separator)) {
            compilerPatternError(reader,at,"a repeated capture stands alone, as in items.separated(by: \",\")");
            return 0;
        }
        part = part->a->a;
    }
    if (!part || part->kind != RangeNodeName || part->generics || part->flags) {
        compilerPatternError(reader,at,"expected a member name");
        return 0;
    }
    RangeNode *member = findMember(target,part->name);
    if (!member || (!constructionInput(member) && !(repeated && (member->flags & RangeFlagMany)))) {
        typeError(reader->typer,part,"@literal on %s cannot capture '%s': not a stored input",target->name,part->name);
        return 0;
    }
    for (size_t i = 0; i < captures->itemCount; ++i) if (captures->items[i] == member) {
        typeError(reader->typer,part,"@literal captures '%s' twice",part->name);
        return 0;
    }
    part->resolvedDeclaration = member;
    listMeaning(reader->typer->report,part,part->name,member);
    rangeNodeAppend(reader->typer->report->arena,captures,member);
    if (repeated) captures->flags |= RangeFlagMany;
    return 1;
}

void checkBracketPattern(PatternReader *reader, long count);

static void checkStructuredLiteral(Typer *typer, RangeMacroApplication *app)
{
    RangeNode *site = app->attribute;
    RangeNode *parts = site->itemCount == 1 ? site->items[0]->a : NULL;
    if (!parts || parts->kind != RangeNodeList || !(parts->flags & RangeFlagImplicit)) {
        typeError(typer,site,"@literal on a construct needs a pattern block");
        return;
    }
    app->captures = rangeNodeCreate(typer->report->arena,RangeNodeList,site->path,site->line,site->column);
    PatternReader reader = {typer,app,parts};
    checkBracketPattern(&reader,(long)parts->itemCount);
}

static RangeNode *literalCollection(Typer *typer, RangeNode *element, RangeNode *at, RangeNode **append)
{
    RangeNode *selected = constructApplying(typer,BuiltinLiteral,at,
        "a list without an expected collection needs exactly one @default bracket literal");
    if (!selected) return NULL;
    RangeMacroApplication *app = builtinApplication(selected,BuiltinLiteral)->macroApplication;
    if (!typeApplicationOnDemand(typer,app)) return NULL;
    RangeNode *list = collectionOf(typer,selected,element,at,append);
    if (!list || !(app->captures->flags & RangeFlagMany)) {
        typeError(typer,at,"@default bracket literal '%s' needs a repeated capture, one type parameter and one @insertion method taking that element type",selected->name);
        return NULL;
    }
    return list;
}

/* Captures become labelled inputs of an ordinary construction, so each
 * expression receives its member's specialized type. A repeated field
 * gets a collection argument, not another application of the same rule. */
static RangeNode *typeCapturedInputs(Typer *typer, SourceScope *scope, RangeNode *expr,
                                     RangeNode *type, RangeNode *captures, RangeNode *context)
{
    RangeArena *arena = typer->report->arena;
    int repeated = captures->flags & RangeFlagMany;
    if (!repeated && expr->itemCount != captures->itemCount) {
        typeError(typer,expr,"a %s literal takes %zu values; found %zu",type->resolvedDeclaration->name,captures->itemCount,expr->itemCount);
        return NULL;
    }
    RangeNode *call = rangeNodeCreate(arena,RangeNodeCall,expr->path,expr->line,expr->column);
    call->a = rangeNodeCreate(arena,RangeNodeName,expr->path,expr->line,expr->column);
    call->a->name = type->resolvedDeclaration->name;
    call->a->resolvedDeclaration = type->resolvedDeclaration;
    for (size_t i = 0; i < captures->itemCount; ++i) {
        RangeNode *value = repeated ? expr : expr->items[i];
        RangeNode *arg = rangeNodeCreate(arena,RangeNodeArgument,value->path,value->line,value->column);
        arg->name = captures->items[i]->name;
        arg->a = value;
        if (repeated) {
            arg->a = rangeNodeCreate(arena,RangeNodeList,value->path,value->line,value->column);
            arg->a->flags |= RangeFlagImplicit;
            for (size_t j = 0; j < value->itemCount; ++j) rangeNodeAppend(arena,arg->a,value->items[j]);
        }
        rangeNodeAppend(arena,call,arg);
    }
    finding(typer,expr)->lowered = call;
    return finding(typer,call)->type = typeConstructionOf(typer,scope,call,type,call->items,call->itemCount,context);
}

/* `[a, b]`: a collection holding the values in order. Where a collection is
 * expected, one whose type declares an @insertion function, it is that one;
 * elsewhere @default supplies the collection: the first value that has
 * a type of its own decides, else the first literal's default. What runs is
 * a block that makes an empty collection, adds each value with its
 * @insertion function, called by its role as `for … in` calls the
 * @iteration one, and gives the collection. */
static RangeNode *typeList(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *expected, RangeNode *context)
{
    RangeArena *arena = typer->report->arena;
    RangeNode *list = expected ? optionalWrapped(typer,expected,NULL) : NULL, *append = NULL, *element = NULL;
    size_t count = 0, decided = expr->itemCount;
    if (!list) list = expected;
    if (!expr->itemCount && !(expr->flags & RangeFlagImplicit)) {
        typeError(typer,expr,"'[ ]' holds no value to take a type from; an empty collection is made by its type, as in Array<Int>()");
        return NULL;
    }
    if (list && list->kind == RangeNodeSpecialization) append = insertionFunction(list->resolvedDeclaration,&count);
    if (!(expr->flags & RangeFlagImplicit) && list && list->kind == RangeNodeSpecialization) {
        RangeNode *site = builtinApplication(list->resolvedDeclaration,BuiltinLiteral);
        if (site) {
            if (!typeApplicationOnDemand(typer,site->macroApplication)) return NULL;
            RangeNode *captures = site->macroApplication->captures;
            if (!(captures->flags & RangeFlagMany) || !append)
                return typeCapturedInputs(typer,scope,expr,list,captures,context);
        }
    }
    if (append && count == 1 && append->itemCount == 1) element = signatureType(typer,append,append->items[0],list);
    else list = NULL;
    // A trailing {} has its input's collection type, even without a child.
    if ((expr->flags & RangeFlagImplicit) && !element) {
        typeError(typer,expr,"a trailing list needs a collection input with one @insertion function");
        return NULL;
    }
    if (!element) {
        decided = 0;
        for (size_t i = expr->itemCount; i-- > 0;) if (!takesType(expr->items[i])) decided = i;
        element = typeOf(typer,scope,expr->items[decided],NULL,context);
        if (!element) {
            char what[64]; snprintf(what,sizeof(what),"value %zu of this list",decided + 1);
            (void)givesNothing(typer,expr->items[decided],NULL,what);
        }
        // Values of different types that one macro holds make a list of its values.
        for (size_t i = 0; element && !deferredType(typer,element) && i < expr->itemCount; ++i) {
            RangeNode *other = i == decided ? NULL : typeUnasked(typer,scope,expr->items[i],context);
            if (!other || other == element || deferredType(typer,other)) continue;
            RangeNode *both = holdingBoth(typer,element,other,expr->items[i]);
            if (both && macroUnion(both) && both != element) { element = both; decided = expr->itemCount; }
        }
        if (element && !deferredType(typer,element)) {
            list = literalCollection(typer,element,expr,&append);
        }
        if (!list) {
            for (size_t i = 0; i < expr->itemCount; ++i) if (i != decided) (void)typeOf(typer,scope,expr->items[i],element,context);
            return element && deferredType(typer,element) ? element : NULL;
        }
    }
    RangeNode *block = rangeNodeCreate(arena,RangeNodeBlock,expr->path,expr->line,expr->column);
    RangeNode *held = rangeNodeCreate(arena,RangeNodeState,expr->path,expr->line,expr->column);
    RangeNode *made = rangeNodeCreate(arena,RangeNodeCall,expr->path,expr->line,expr->column);
    made->a = rangeNodeCreate(arena,RangeNodeName,expr->path,expr->line,expr->column);
    made->a->name = list->resolvedDeclaration->name;
    made->a->resolvedDeclaration = list->resolvedDeclaration;
    held->name = "["; /* no source can write it */
    held->flags |= RangeFlagImplicit;
    held->a = made;
    rangeNodeAppend(arena,block,held);
    finding(typer,made)->type = finding(typer,held)->type = typeConstructionOf(typer,scope,made,list,NULL,0,context);
    finding(typer,held)->found |= RangeFlagTyped;
    RangeNode *key = typeOnDemand(typer,append,list);
    for (size_t i = 0; i <= expr->itemCount; ++i) {
        RangeNode *value = i < expr->itemCount ? expr->items[i] : NULL, *at = value ? value : expr;
        RangeNode *name = rangeNodeCreate(arena,RangeNodeName,at->path,at->line,at->column);
        name->name = held->name;
        name->integer = RangeNameRead;
        finding(typer,name)->resolvedDeclaration = held;
        finding(typer,name)->type = list;
        if (!value) { block->a = name; break; }
        RangeNode *actual = i == decided ? element : typeOf(typer,scope,value,element,context);
        char what[64]; snprintf(what,sizeof(what),"value %zu of this list",i + 1);
        coerce(typer,value,element,actual,what);
        RangeNode *call = rangeNodeCreate(arena,RangeNodeCall,at->path,at->line,at->column);
        RangeNode *argument = rangeNodeCreate(arena,RangeNodeArgument,at->path,at->line,at->column);
        RangeNode *line = rangeNodeCreate(arena,RangeNodeExpressionStatement,at->path,at->line,at->column);
        call->a = rangeNodeCreate(arena,RangeNodeMemberAccess,at->path,at->line,at->column);
        call->a->a = name;
        finding(typer,call->a)->resolvedDeclaration = append;
        if (keyOf(append->owner,list)) finding(typer,call->a)->specialization = key;
        argument->a = value;
        rangeNodeAppend(arena,call,argument);
        line->a = call;
        rangeNodeAppend(arena,block,line);
    }
    finding(typer,block)->type = list;
    finding(typer,expr)->lowered = block;
    return list;
}

/* `a + b` and `-a`: the function the operator names on the operand's type.
 * Its parameter and result are typed in that type, as a method's are, so
 * inside Int<bits: 8> `#target.name` is Int<bits: 8>. A function with a body is
 * called: that call, typed, is what runs in the operator's place. A builtin
 * one is the C primitive its name selects, lowered where the operator is. */
static RangeNode *typeOperator(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *operand,
                               RangeNode *right, RangeNode *context)
{
    RangeNode *function = operatorMeant(typer,scope,operand,expr->name,expr->kind == RangeNodeBinary,expr->b,right,context,expr);
    char t[160];
    describeType(t,sizeof(t),operand);
    if (!function) {
        if (expr->kind == RangeNodeBinary && !right) (void)typeOf(typer,scope,expr->b,NULL,context);
        char why[200]; faceReason(why,sizeof(why),operand);
        typeError(typer,expr,"'%s' is not declared on %s%s",expr->name,t,why);
        return NULL;
    }
    if ((function->flags & RangeFlagBuiltin) && (same(expr->name,"!") || shortCircuit(function))
        && operand->resolvedDeclaration != typer->boolean)
        typeError(typer,expr,"builtin '%s' is a C primitive of the condition type only; %s declares it",expr->name,t);
    finding(typer,expr)->resolvedDeclaration = function;
    SourceScope ownerScope = {.owner=operand->resolvedDeclaration};
    SourceScope functionScope = {.owner=function,.parent=&ownerScope};
    if (expr->kind == RangeNodeBinary) {
        RangeNode *parameter = declaredTypeIn(typer,&functionScope,function->items[0],operand);
        if (!right) right = typeOf(typer,scope,expr->b,parameter,context);
        if (!right) return NULL;
        if (parameter == operand && right != operand && optionalWrapped(typer,parameter,NULL) != right && !deferredType(typer,right)) {
            char r[160]; describeType(r,sizeof(r),right);
            typeError(typer,expr,"operator '%s' requires matching types; found %s and %s",expr->name,t,r);
            return NULL;
        }
        char what[160]; snprintf(what,sizeof(what),"the right operand of '%s'",expr->name);
        coerce(typer,expr->b,parameter,right,what);
    }
    RangeNode *type = callResult(typer,&functionScope,function,operand,expr);
    if (!(function->flags & RangeFlagBuiltin)) {
        // The call the operator stands for, already typed: receiver.op(other: b).
        RangeArena *arena = typer->report->arena;
        RangeNode *callee = rangeNodeCreate(arena,RangeNodeMemberAccess,expr->path,expr->line,expr->column);
        callee->a = expr->a;
        callee->resolvedDeclaration = function;
        callee->type = type;
        if (keyOf(function->owner,operand)) callee->specialization = typeOnDemand(typer,function,operand);
        RangeNode *call = rangeNodeCreate(arena,RangeNodeCall,expr->path,expr->line,expr->column);
        call->a = callee;
        call->type = type;
        if (expr->kind == RangeNodeBinary) {
            RangeNode *argument = rangeNodeCreate(arena,RangeNodeArgument,expr->path,expr->line,expr->column);
            argument->name = inputLabel(function->items[0]);
            argument->a = expr->b;
            rangeNodeAppend(arena,call,argument);
        }
        finding(typer,expr)->lowered = call;
    }
    return type;
}

static RangeNode *typeSwitch(Typer *, SourceScope *, RangeNode *, RangeNode *, RangeNode *, RangeNode *);
static RangeNode *typeExpression(Typer *, SourceScope *, RangeNode *, RangeNode *, RangeNode *);

/* `derived a: b * 2` and `derived b: a + 1` compute each from the other, so
 * neither has a value; any other declarations whose types wait on each
 * other have no type. The cycle is named in source order. */
static void derivedCycle(Typer *typer, RangeNode *declaration, RangeNode **cycle, size_t count)
{
    int derived = 1;
    for (size_t i = 0; i < count; ++i) derived &= cycle[i]->kind == RangeNodeDerived;
    if (!derived) { typeError(typer,declaration,"the type of '%s' depends on itself",declaration->name); return; }
    if (count == 1) { typeError(typer,declaration,"'%s' is derived from itself; it must be state",declaration->name); return; }
    RangeNode *sorted[64];
    for (size_t i = 0; i < count; ++i) {
        size_t j = i;
        for (; j > 0 && (sorted[j - 1]->line > cycle[i]->line
                         || (sorted[j - 1]->line == cycle[i]->line && sorted[j - 1]->column > cycle[i]->column)); --j)
            sorted[j] = sorted[j - 1];
        sorted[j] = cycle[i];
    }
    char names[512] = "";
    for (size_t i = 0; i < count; ++i) {
        size_t used = strlen(names);
        snprintf(names + used,sizeof(names) - used,"%s'%s'",i == 0 ? "" : i + 1 == count ? " and " : ", ",sorted[i]->name);
    }
    typeError(typer,sorted[0],"%s are derived from each other; one of them must be state",names);
}

/* A local of a block in scope whose statement is not typed yet: it is
 * declared later than where it is read. Names a pattern binds are declared
 * by their case tests. */
static int declaredLater(RangeNode *key, SourceScope *scope, RangeNode *declaration)
{
    if ((declaration->kind != RangeNodeLet && declaration->kind != RangeNodeState && declaration->kind != RangeNodeDerived)
        || (found(key,declaration)->found & RangeFlagTyped)) return 0;
    for (; scope; scope = scope->parent)
        if (scope->owner && scope->owner->kind == RangeNodeBlock && !same(scope->owner->name,"bindings"))
            for (size_t i = 0; i < scope->owner->itemCount; ++i) if (scope->owner->items[i] == declaration) return 1;
    return 0;
}

/* The local, binding, or parameter a splice `#width` names: one declared, in
 * the scopes the #graph block is written in, before it. */
static RangeNode *spliceLocal(RangeNode *key, SourceScope *scope, const char *name)
{
    for (SourceScope *at = scope; at; at = at->parent) {
        RangeNode *owner = at->owner;
        for (size_t i = 0; owner && owner->kind != RangeNodeUnit && i < owner->itemCount; ++i) {
            RangeNode *item = owner->items[i];
            if ((rangeNodeDeclaresValue(item->kind) || item->kind == RangeNodeParameter) && same(item->name,name)
                && !declaredLater(key,scope,item)) return item;
        }
    }
    return NULL;
}

/* Quoted code is typed where it lands; its splices are typed where the
 * macro runs. `#target` is the declaration the macro is attached to; any
 * other `#x` is the macro's local x. A nested macro's splices are its own. */
static void typeSplices(Typer *typer, SourceScope *scope, RangeNode *node)
{
    if (!node || node->kind == RangeNodeMacro) return;
    if (spliceChain(node)) {
        RangeNode *root = node;
        while (root->kind != RangeNodeEnvironment) root = root->a;
        RangeNode *local = same(root->name,"target") ? NULL : spliceLocal(typer->key,scope,root->name);
        if (!local && !same(root->name,"target"))
            typeError(typer,root,"#%s names no macro local declared before this #graph block; # with the type the macro is for, as in #Construct, is the declaration it is attached to",root->name);
        else {
            finding(typer,root)->resolvedDeclaration = local;
            (void)typeOf(typer,scope,node,NULL,NULL);
        }
        return;
    }
    typeSplices(typer,scope,node->a); typeSplices(typer,scope,node->b); typeSplices(typer,scope,node->c);
    typeSplices(typer,scope,node->generics); typeSplices(typer,scope,node->annotations); typeSplices(typer,scope,node->rhsReference);
    for (size_t i = 0; i < node->itemCount; ++i) typeSplices(typer,scope,node->items[i]);
}

static void analyzeBinary(Typer *, RangeNode *);

/* An expression's type. A case test's narrowing holds beyond it only
 * through `&` and `|`; reads of a narrowed value read its payload. */
static RangeNode *typeOf(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *expected, RangeNode *context)
{
    if (!expr) return NULL;
    RangeFacts *facts = found(typer->key,expr);
    if (facts->narrowed) return facts->type; /* a read narrowed where it is written keeps that narrowing */
    finding(typer,expr)->lowered = NULL; /* typing records it afresh */
    size_t mark = typer->narrowedCount;
    int logic = expr->kind == RangeNodeBinary && (same(expr->name,"&") || same(expr->name,"|"));
    RangeNode *type;
    if (logic && same(expr->name,"|")) {
        type = typeEither(typer,scope,expr,context);
        finding(typer,expr)->type = type;
    } else type = typeExpression(typer,scope,expr,expected,context);
    if (!type && (expr->kind == RangeNodeBinary || expr->kind == RangeNodeUnary)) {
        // An operand is a value: a call that gives nothing is none.
        char what[64]; snprintf(what,sizeof(what),"an operand of '%s'",expr->name);
        if (!givesNothing(typer,expr->a,NULL,what) && expr->kind == RangeNodeBinary) (void)givesNothing(typer,expr->b,NULL,what);
    }
    RangeNode *lowered = found(typer->key,expr)->lowered;
    if (!logic && !(lowered && lowered->kind == RangeNodeCaseTest) && !narrowingCall(typer,expr) && !directTypeTest(typer,expr))
        typer->narrowedCount = mark;
    type = narrowedRead(typer,expr,type);
    if (expr->kind == RangeNodeBinary && type) analyzeBinary(typer,expr);
    return type;
}

/* What a macro's face gives every type applying it, as members a value of
 * the macro's values reads; kept beside the enum, computed once. */
static RangeNode *valuesFace(Typer *typer, RangeNode *type, RangeNode *at)
{
    RangeNode *values = type->resolvedDeclaration;
    if (values->a) return values->a;
    RangeNode *atom = rangeNodeCreate(typer->report->arena,RangeNodeName,at->path,at->line,at->column);
    atom->name = values->owner->name;
    atom->flags = RangeFlagMacroType;
    return values->a = faceMembers(typer,atom,values->name,at,0);
}

/* Whether a face member's signature names the face itself, which stands for
 * a different type in each case. */
static int namesFace(const RangeNode *member, const char *face)
{
    if (member->kind != RangeNodeFunction) return same(member->typeName,face);
    for (size_t i = 0; i < member->itemCount; ++i)
        if (member->items[i]->kind == RangeNodeParameter && member->items[i]->b && same(member->items[i]->b->name,face)) return 1;
    return member->b && same(member->b->name,face);
}

static int mutates(Typer *, RangeNode *, RangeNode *);

/* `fruit.weight()` or `fruit.name` on a value of a macro's values: what the
 * macro's face gives every type, read through each case, as the switch node
 * over the cases it is lowered to, evaluating fruit once: one arm per type,
 * `.Apple(let <face value>)` giving `<face value>.weight()`, and so on.
 * A function without a result is called in each arm's body instead. Each arm
 * holds a copy of the value, so a function that changes its receiver is not
 * called this way. `access` is the member access, `call` the call of it, if
 * any. */
static RangeNode *typeFaceRead(Typer *typer, SourceScope *scope, RangeNode *access, RangeNode *call, RangeNode *type, RangeNode *context)
{
    RangeNode *values = type->resolvedDeclaration, *face = valuesFace(typer,type,access);
    if (!face) return NULL;
    RangeNode *member = call ? calledFunction(typer,typer->report,scope,face,NULL,NULL,access->name,call,call) : findMember(face,access->name);
    if (!member && !call && findFunction(face,access->name)) {
        typeError(typer,access,"'%s.%s' is a function; call it",values->name,access->name);
        return NULL;
    }
    if (!member) {
        typeError(typer,access,"%s has no %s '%s': a %s value has what @%s gives every type applying it; "
                  "related: 'value = %s' narrows a value to the type it holds",values->name,call ? "function" : "member",
                  access->name,values->name,values->owner->name,values->itemCount ? values->items[0]->name : "Type");
        return NULL;
    }
    if (namesFace(member,values->name)) {
        typeError(typer,access,"a %s value has no '%s': its signature names the type applying @%s, which differs from "
                  "value to value",values->name,access->name,values->owner->name);
        return NULL;
    }
    // A call yields a value when the function gives one: the result its
    // signature declares, or, with a body, what each type's own returns give.
    int yields = !call || member->b;
    for (size_t i = 0; call && i < values->itemCount; ++i) {
        RangeNode *held = memberTypeIn(typer,type,values->items[i]->items[0]);
        RangeNode *function = calledFunction(typer,typer->report,scope,held->resolvedDeclaration,held,NULL,access->name,call,NULL);
        if (function && mutates(typer,function,keyOf(held->resolvedDeclaration,held))) {
            typeError(typer,access,"%s's '%s' changes its receiver; calling it on a %s value is not implemented",
                      held->resolvedDeclaration->name,access->name,values->name);
            return NULL;
        }
        SourceScope ownerScope = {.owner=held->resolvedDeclaration}, functionScope = {.owner=function,.parent=&ownerScope};
        if (function && !yields && callResult(typer,&functionScope,function,held,access)) yields = 1;
    }
    RangeArena *arena = typer->report->arena;
    RangeNode *node = rangeNodeCreate(arena,RangeNodeSwitch,access->path,access->line,access->column);
    if (yields) node->flags |= RangeFlagValue;
    node->a = access->a;
    for (size_t i = 0; i < values->itemCount; ++i) {
        RangeNode *entry = values->items[i];
        RangeNode *arm = rangeNodeCreate(arena,RangeNodeSwitchCase,access->path,access->line,access->column);
        RangeNode *pattern = rangeNodeCreate(arena,RangeNodePattern,access->path,access->line,access->column);
        pattern->integer = RangePatternCase;
        pattern->name = entry->name;
        pattern->flags |= RangeFlagApplication | RangeFlagImplicit;
        pattern->c = rangeNodeCreate(arena,RangeNodeBlock,access->path,access->line,access->column);
        pattern->c->name = "bindings";
        RangeNode *held = rangeNodeCreate(arena,RangeNodeLet,access->path,access->line,access->column);
        held->name = "face value";
        held->flags |= RangeFlagImplicit;
        rangeNodeAppend(arena,pattern->c,held);
        RangeNode *bind = rangeNodeCreate(arena,RangeNodePattern,access->path,access->line,access->column);
        bind->integer = RangePatternBind;
        bind->a = held;
        RangeNode *argument = rangeNodeCreate(arena,RangeNodeArgument,access->path,access->line,access->column);
        argument->a = bind;
        rangeNodeAppend(arena,pattern,argument);
        arm->c = pattern->c;
        rangeNodeAppend(arena,arm,pattern);
        RangeNode *read = rangeNodeCreate(arena,RangeNodeMemberAccess,access->path,access->line,access->column);
        read->name = access->name;
        read->a = rangeNodeCreate(arena,RangeNodeName,access->path,access->line,access->column);
        read->a->name = held->name;
        arm->a = read;
        if (call) {
            // The arguments are written once; only the arm that runs evaluates them.
            arm->a = rangeNodeCreate(arena,RangeNodeCall,call->path,call->line,call->column);
            arm->a->a = read;
            for (size_t j = 0; j < call->itemCount; ++j) rangeNodeAppend(arena,arm->a,call->items[j]);
        }
        if (!yields) {
            arm->b = rangeNodeCreate(arena,RangeNodeBlock,access->path,access->line,access->column);
            RangeNode *statement = rangeNodeCreate(arena,RangeNodeExpressionStatement,access->path,access->line,access->column);
            statement->a = arm->a;
            rangeNodeAppend(arena,arm->b,statement);
            arm->a = NULL;
        }
        rangeNodeAppend(arena,node,arm);
    }
    finding(typer,call ? call : access)->lowered = node;
    return typeSwitch(typer,scope,node,NULL,context,typer->output);
}

/* `=` or `!=` as the case test it is lowered to: `=` narrows as the test
 * does; `!=` is its negation, which narrows nothing. */
static RangeNode *typeLoweredTest(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *test, RangeNode *context)
{
    size_t mark = typer->narrowedCount;
    RangeNode *result = typeCaseTest(typer,scope,test,context);
    if (same(expr->name,"=")) { finding(typer,expr)->lowered = test; return result; }
    typer->narrowedCount = mark;
    RangeArena *arena = typer->report->arena;
    RangeNode *negation = rangeNodeCreate(arena,RangeNodeUnary,expr->path,expr->line,expr->column);
    negation->name = "!";
    negation->a = test;
    finding(typer,expr)->lowered = negation;
    return finding(typer,negation)->type = typeOperator(typer,scope,negation,result,NULL,context);
}

/* `fruit = Apple`: whether a value of a macro's values holds an Apple. */
static RangeNode *typeTypeTest(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *type, RangeNode *named, RangeNode *context)
{
    RangeNode *values = type->resolvedDeclaration, *entry = enumCase(values,named->name);
    finding(typer,expr->b)->resolvedDeclaration = named;
    // `each = T`, checked once: T is its face, which no case holds; `=`
    // narrows a stable value to it. Each use tests for the type it binds.
    if (faceDeclaration(named)) {
        RangeNode **slot = genericSlot(typer->key,named->owner);
        if (same(expr->name,"=") && slot && *slot && narrowablePath(typer->key,expr->a)) pushNarrowed(typer,expr->a,NULL,*slot);
        return typer->booleanType;
    }
    if (!entry || memberTypeIn(typer,type,entry->items[0])->resolvedDeclaration != named) {
        typeError(typer,expr->b,"%s does not apply @%s, so a %s value never holds one",named->name,values->owner->name,values->name);
        return NULL;
    }
    RangeNode *test = caseTest(typer,scope,expr,expr->a,(CaseForm){entry->name,NULL,NULL},context);
    test->b->flags |= RangeFlagImplicit;
    return typeLoweredTest(typer,scope,expr,test,context);
}

/* A bare name that names a construct or an enum: the type `fruit = Apple`
 * tests for. A generic function's type parameter names the one its
 * specialization binds: `each = T` in nearest<T> tests for a Spacing where
 * T is Spacing. */
static RangeNode *namedType(Typer *typer, SourceScope *scope, RangeNode *expr)
{
    if (!expr || expr->kind != RangeNodeName || expr->generics || (expr->flags & ~RangeFlagEarlier)) return NULL;
    RangeNode *declaration = nameLookup(typer->report,scope,expr);
    RangeNode **slot = declaration && declaration->kind == RangeNodeTypeParameter ? genericSlot(typer->key,declaration) : NULL;
    if (slot && *slot && (*slot)->kind == RangeNodeSpecialization) declaration = (*slot)->resolvedDeclaration;
    return declaration && (declaration->kind == RangeNodeConstruct || declaration->kind == RangeNodeEnum) ? declaration : NULL;
}

static CaseForm caseForm(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *context)
{
    CaseForm form = {0};
    RangeNode *callee = expr && expr->kind == RangeNodeCall ? expr->a : expr;
    if (!callee || (callee->kind != RangeNodeCase && callee->kind != RangeNodeMemberAccess) || !callee->name) return form;
    if (literalWord(callee)) form.path = callee;
    if (callee->kind == RangeNodeMemberAccess) {
        RangeNode *optional = optionalPath(typer,scope,callee->a,context);
        RangeNode *owner = optional ? optional->resolvedDeclaration : typePath(typer->report,scope,callee->a);
        if (!owner || owner->kind != RangeNodeEnum || !enumCase(owner,callee->name)) return form;
        form.path = callee->a;
    }
    form.name = callee->name;
    form.call = expr != callee ? expr : NULL;
    return form;
}

/* The enum a form's written type path names, in the place of `expected`. */
static RangeNode *caseFormType(Typer *typer, SourceScope *scope, RangeNode *path, RangeNode *expected, RangeNode *context, RangeNode *at)
{
    if (literalWord(path)) return literalEnum(typer,path,expected);
    RangeNode *optional = optionalPath(typer,scope,path,context);
    return optional ? optional : pathEnum(typer,scope,typePath(typer->report,scope,path),path,expected,context,at);
}

/* What the arguments of a case form read: CaseBinds for `let`, `_` and a
 * form that holds one, CaseCompares for any other value. A case in an
 * argument, itself holding nothing else, is neither: it reads as a pattern
 * or as a value, as the rest of the form does. */
enum { CaseBinds = 1, CaseCompares = 2 };

static int caseFormReads(Typer *typer, SourceScope *scope, CaseForm form, RangeNode *context)
{
    int reads = 0;
    for (size_t i = 0; form.call && i < form.call->itemCount; ++i) {
        RangeNode *value = form.call->items[i]->a;
        CaseForm inner = caseForm(typer,scope,value,context);
        reads |= value->kind == RangeNodePattern ? CaseBinds : inner.name ? caseFormReads(typer,scope,inner,context) : CaseCompares;
    }
    return reads;
}

/* The first argument of a form that is a value. */
static RangeNode *comparedArgument(Typer *typer, SourceScope *scope, CaseForm form, RangeNode *context)
{
    for (size_t i = 0; form.call && i < form.call->itemCount; ++i) {
        RangeNode *value = form.call->items[i]->a;
        if (value->kind == RangeNodePattern) continue;
        CaseForm inner = caseForm(typer,scope,value,context);
        if (!inner.name) return form.call->items[i];
        RangeNode *nested = comparedArgument(typer,scope,inner,context);
        if (nested) return nested;
    }
    return NULL;
}

/* `subject = form` when the form is a case test: *tests is set, and the
 * result is its type. A form of values only is left to be compared by `=`,
 * and so is a case of what an optional subject holds, or of another type,
 * which is what `=` reports. A macro's values have no cases. */
static RangeNode *typeCaseComparison(Typer *typer, SourceScope *scope, RangeNode *expr, CaseForm form, RangeNode *left, RangeNode *context, int *tests)
{
    int reads = caseFormReads(typer,scope,form,context), binds = (reads & CaseBinds) != 0;
    if (reads == (CaseBinds | CaseCompares)) {
        RangeNode *compared = comparedArgument(typer,scope,form,context);
        char field[128] = "this field";
        if (compared->name) snprintf(field,sizeof(field),"'%s'",compared->name);
        typeError(typer,compared,"a case form binds or compares, not both: bind %s with let and test it with &",field);
        *tests = 1;
        return NULL;
    }
    if (macroUnion(left) || reads == CaseCompares) return NULL;
    if (left && !deferredType(typer,left) && !binds) {
        if (form.path && caseFormType(typer,scope,form.path,left,context,expr) != left) return NULL;
        RangeNode *held = isEnum(left) && !enumCase(left->resolvedDeclaration,form.name) ? optionalWrapped(typer,left,NULL) : NULL;
        if (isEnum(held) && enumCase(held->resolvedDeclaration,form.name)) return NULL;
    }
    *tests = 1;
    if (!left) return NULL; /* reported already */
    return typeLoweredTest(typer,scope,expr,caseTest(typer,scope,expr,expr->a,form,context),context);
}

/* `Phase = form`, with the enum's bare name on the left: inside its own
 * functions, the comparison of its receiver. */
static RangeNode *typeReceiverComparison(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *named, RangeNode *context)
{
    if (!typer->function || !typer->function->typeName || !isEnum(context) || context->resolvedDeclaration != named) {
        typeError(typer,expr->a,"'%s' names a type; its receiver is available only in its own functions",named->name);
        return NULL;
    }
    RangeArena *arena = typer->report->arena;
    RangeNode *comparison = rangeNodeCreate(arena,RangeNodeBinary,expr->path,expr->line,expr->column);
    comparison->name = expr->name;
    comparison->a = receiverSubject(arena,expr->a);
    comparison->b = expr->b;
    RangeNode *type = typeOf(typer,scope,comparison,NULL,context);
    RangeNode *lowered = found(typer->key,comparison)->lowered;
    finding(typer,expr)->lowered = lowered ? lowered : comparison;
    return type;
}

static RangeNode *typeExpression(Typer *typer, SourceScope *scope, RangeNode *expr, RangeNode *expected, RangeNode *context)
{
    if (!expr) return NULL;
    RangeNode *type = NULL;
    switch (expr->kind) {
    case RangeNodeInteger: case RangeNodeFloat: case RangeNodeString:
        type = typeLiteral(typer,expr,expr,expected);
        // An interpolated value is typed where it is written, and written as
        // text: an integer or a float of any type that holds one, a case
        // without payloads (a boolean among them), or text of any type that
        // holds it; at macro time also a declaration, by its name.
        for (size_t i = 0; expr->kind == RangeNodeString && i < expr->itemCount; ++i) {
            RangeNode *part = expr->items[i];
            if (part->flags & RangeFlagLiteral) continue;
            RangeNode *written = typeOf(typer,scope,part->a,NULL,context);
            if (!written || ((typer->macro || typer->arguments) && macroTimeType(typer,written))) continue;
            RangeNode *declaration = written->kind == RangeNodeSpecialization ? written->resolvedDeclaration : NULL;
            if (declaration && (scalarDeclaration(declaration) || bytesDeclaration(declaration) || declaration == typer->boolean
                || (isEnum(written) && !enumPayloads(declaration)) || (type && declaration == type->resolvedDeclaration))) continue;
            char name[160]; describeType(name,sizeof(name),written);
            typeError(typer,part->a,"an interpolated value is an integer, a float, a case without payloads, or a string; this one is %s",name);
        }
        break;
    case RangeNodeName: {
        if (expr->flags & RangeFlagImplicit) {
            // The receiver, inside an enum's own functions.
            finding(typer,expr)->resolvedDeclaration = methodReceiver(typer->report,typer->function);
            type = context;
            break;
        }
        RangeNode *declaration = nameLookup(typer->report,scope,expr);
        finding(typer,expr)->resolvedDeclaration = declaration;
        if (declaration && declaredLater(typer->key,scope,declaration)) {
            typeError(typer,expr,"'%s' is read before its declaration",expr->name);
            break;
        }
        if (!declaration) break;
        if (rangeNodeDeclaresValue(declaration->kind) || declaration->kind == RangeNodeParameter) {
            if (declaration->flags & RangeFlagMany) typeError(typer,expr,"'%s' holds @many storage and is not a value",expr->name);
            // The type was computed where the name was declared, in this same
            // context; a use does not re-derive it (or rerun its laws).
            else if (found(typer->key,declaration)->type) type = found(typer->key,declaration)->type;
            else {
                // `let a: b  let b: a` has no type: each is the other's.
                size_t depth = typer->typingCount;
                for (size_t i = 0; i < depth; ++i)
                    if (typer->typing[i] == declaration) {
                        derivedCycle(typer,declaration,typer->typing + i,depth - i);
                        depth = SIZE_MAX;
                        break;
                    }
                if (depth == SIZE_MAX) break;
                if (depth == sizeof(typer->typing)/sizeof(*typer->typing)) { typeError(typer,expr,"'%s' is derived through too many values to type",expr->name); break; }
                typer->typing[typer->typingCount++] = declaration;
                type = declaredTypeIn(typer,scope,declaration,context);
                --typer->typingCount;
            }
        } else if (declaration->kind == RangeNodeFunction) typeError(typer,expr,"'%s' is a function; call it",expr->name);
        else if ((typer->macro || typer->arguments) && (declaration->kind == RangeNodeConstruct || declaration->kind == RangeNodeEnum
                                                         || (declaration->kind == RangeNodeTypeParameter && !expr->generics))) {
            // At macro time a type is a value of its grammar kind. Written
            // bare, it is the declaration: `written.output != Bool` compares
            // declarations, and `@wraps(type: Int)` passes one; a type
            // parameter is its TypeParameter, as `@narrows(to: Kept)` passes. Written with
            // generic arguments, it is the specialization they select, which
            // is interned, so `Array<Int> = Array<Int>`; one that holds only
            // its declaration's defaults is what the bare name names, the
            // declaration: `Int<bits: 64, signed: true> = Int`.
            if (expr->generics) {
                RangeNode *specialization = specialize(typer,scope,declaration,expr->generics,context,expr);
                if (!specialization) break;
                finding(typer,expr)->specialization = specialization;
            }
            RangeNode *kind = declaration->grammarDefinition;
            if (kind && kind->kind == RangeNodeConstruct) type = specialize(typer,NULL,kind,NULL,NULL,expr);
        } else if (declaration->kind == RangeNodeTypeParameter || declaration->kind == RangeNodeConstruct || declaration->kind == RangeNodeEnum)
            typeError(typer,expr,"'%s' names a type, not a value",expr->name);
        if (isFunctionType(type) && (expr != typer->closureSite || !isFunctionType(expected))) {
            typeError(typer,expr,"'%s' holds a closure: call it, as in %s(…), or pass it on to a function-typed parameter; "
                      "it runs only while the call it was passed to runs, so it is not stored, returned, or held in a value",
                      expr->name,expr->name);
            type = NULL;
        }
        break;
    }
    case RangeNodeClosure:
        if (expr != typer->closureSite || !isFunctionType(expected)) {
            typeError(typer,expr,"a closure is an argument for a function-typed parameter, as in xs.filter(where: { x in … }); "
                      "it runs only while that call runs, so it is not stored, returned, or held in a value");
            break;
        }
        type = typeClosure(typer,scope,expr,expected,context);
        break;
    case RangeNodeCase: {
        // A literal of T, when every type T admits is written with it, as
        // typeLiteral says: each use types it again as its own type.
        if (literalWord(expr) && faceLiteral(expected,literalRule(expr->resolvedType))) { type = expected; break; }
        // `.red`: a case of the enum the context expects.
        RangeNode *enumeration = caseContext(typer,contextualEnum(typer,expr,expected),expr->name);
        RangeNode *entry = enumeration ? namedCase(typer,enumeration,expr->name,expr) : NULL;
        if (!entry) break;
        if (entry->itemCount) { typeError(typer,expr,"case '%s' carries a payload; write .%s(…)",entry->name,entry->name); break; }
        finding(typer,expr)->resolvedDeclaration = entry;
        type = enumeration;
        break;
    }
    case RangeNodeMemberAccess: {
        RangeNode *optional = optionalPath(typer,scope,expr->a,context);
        RangeNode *owner = optional ? optional->resolvedDeclaration : typePath(typer->report,scope,expr->a);
        if (owner) {
            // `Light.red` is a case; `Outer.Inner` names a type.
            if (nestedDeclaration(owner,expr->name,strlen(expr->name))) {
                typeError(typer,expr,"'%s.%s' names a type, not a value",owner->name,expr->name);
                break;
            }
            if (owner->kind != RangeNodeEnum) { typeError(typer,expr,"'%s' names a type, not a value",owner->name); break; }
            RangeNode *enumeration = optional ? optional : pathEnum(typer,scope,owner,expr->a,expected,context,expr);
            if (enumeration && same(expr->name,"names") && !macroUnion(enumeration) && !enumCase(owner,"names")) {
                type = typeNames(typer,expr,enumeration);
                break;
            }
            RangeNode *entry = enumeration ? namedCase(typer,enumeration,expr->name,expr) : NULL;
            if (!entry) break;
            if (entry->itemCount) { typeError(typer,expr,"case '%s' carries a payload; write %s.%s(…)",entry->name,owner->name,entry->name); break; }
            finding(typer,expr)->resolvedDeclaration = entry;
            type = enumeration;
            break;
        }
        RangeNode *receiver = typeOf(typer,scope,expr->a,NULL,context);
        if (!receiver) break;
        if (deferredType(typer,receiver)) { type = receiver; break; }
        if (isMacroType(receiver)) { type = macroTypeMember(typer,receiver,expr->name,expr); break; }
        if (macroUnion(receiver)) { type = typeFaceRead(typer,scope,expr,NULL,receiver,context); break; }
        RangeNode *declaration = receiver->resolvedDeclaration;
        RangeNode *member = findMember(declaration,expr->name);
        finding(typer,expr)->resolvedDeclaration = member;
        if (member) {
            if (member->flags & RangeFlagMany) typeError(typer,expr,"'%s' holds @many storage and is not a value",expr->name);
            else type = memberType(typer,declaration,member,receiver);
        } else if (findFunction(declaration,expr->name)) typeError(typer,expr,"'%s.%s' is a function; call it",declaration->name,expr->name);
        else if (isEnum(receiver) && enumCase(declaration,expr->name)) caseOffValue(typer,expr,receiver);
        else {
            char t[160], why[200]; describeType(t,sizeof(t),receiver); faceReason(why,sizeof(why),receiver);
            typeError(typer,expr,"%s has no member '%s'%s",t,expr->name,why);
        }
        break;
    }
    case RangeNodeCall:
        type = typeCall(typer,scope,expr,expected,context);
        break;
    case RangeNodeEnvironment: {
        // A splice of a macro local is that local.
        RangeNode *local = found(typer->key,expr)->resolvedDeclaration;
        if (local) { type = found(typer->key,local)->type; break; }
        // `#target`: the declaration the macro is attached to, a value of
        // its target type; `#target.cases` is a member of it. A target with
        // no grammar declaration has fields without Range types; a field C
        // has no adapter for is reported where the macro resolves.
        if (!same(expr->name,"target")) { typeError(typer,expr,"'#%s' names nothing here; in macro code, # with the type the macro is for, as in #Construct, is the declaration it is attached to",expr->name); break; }
        RangeNode *target = typer->macro && typer->macro->b ? typer->macro->b->resolvedDeclaration : NULL;
        if (!typer->macro) typeError(typer,expr,"what a macro is attached to is read only in the macro's body");
        else if (target && target->kind == RangeNodeMacro) type = macroTypeNamed(typer,target->name,expr);
        else if (target && target->kind == RangeNodeConstruct) type = ownSpecialization(typer,target);
        break;
    }
    case RangeNodeBindingArgument: {
        // A binding input is typed where its construction names the binding.
        (void)typeOf(typer,scope,expr->a,NULL,context);
        const char *place = placeText(typer,expr->a);
        typeError(typer,expr,"$%s passes a state to a binding input; this is not one",place ? place : "");
        break;
    }
    case RangeNodeEmission:
        if (!typer->macro) { typeError(typer,expr,"#graph is written only in a macro's body"); break; }
        typeSplices(typer,scope,expr->b);
        break;
    case RangeNodePattern:
        // A case test's pattern argument anywhere else.
        if (expr->integer == RangePatternBind)
            typeError(typer,expr,"'let %s' binds a payload field only in a case test",expr->a->name);
        else typeError(typer,expr,"'_' stands for a payload field only in a case test");
        break;
    case RangeNodeSwitch:
        type = typeSwitch(typer,scope,expr,expected,context,typer->output);
        break;
    case RangeNodeList:
        type = typeList(typer,scope,expr,expected,context);
        break;
    case RangeNodeUnary: {
        if (same(expr->name,"-") && expr->a && expr->a->kind == RangeNodeInteger) {
            // -128 is one literal: the law sees the negative value.
            type = typeLiteral(typer,expr->a,expr,expected);
            break;
        }
        RangeNode *operand = typeOf(typer,scope,expr->a,expected,context);
        if (macroOperand(typer,operand)) type = typer->deferred; /* its operator is chosen at macro time */
        else if (operand) type = typeOperator(typer,scope,expr,operand,NULL,context);
        break;
    }
    case RangeNodeBinary: {
        const char *op = expr->name;
        if (same(op,"..<")) { type = typeInterval(typer,scope,expr,context); break; }
        int comparison = same(op,"<") || same(op,">") || same(op,"<=") || same(op,">=");
        int equality = same(op,"=") || same(op,"!=");
        RangeNode *want = comparison || equality ? NULL : expected;
        RangeNode *left, *right = NULL;
        CaseForm form = equality && !contextual(expr->a) ? caseForm(typer,scope,expr->b,context) : (CaseForm){0};
        RangeNode *receiver = form.name ? namedType(typer,scope,expr->a) : NULL;
        if (receiver && receiver->kind == RangeNodeEnum) { type = typeReceiverComparison(typer,scope,expr,receiver,context); break; }
        // A literal or `.case` takes the other operand's type when that side is neither.
        int rightFirst = contextual(expr->a) && !contextual(expr->b);
        if (rightFirst) {
            right = typeOf(typer,scope,expr->b,want,context);
            left = typeOf(typer,scope,expr->a,right ? right : want,context);
        } else left = typeOf(typer,scope,expr->a,want,context);
        if (!equality) {
            // Any other operator calls the function its left operand's type
            // declares; on a value of a macro type, that is chosen at macro time.
            if (macroOperand(typer,left)) {
                if (!rightFirst) (void)typeOf(typer,scope,expr->b,NULL,context);
                type = typer->deferred;
            } else if (left) type = typeOperator(typer,scope,expr,left,right,context);
            else if (!rightFirst) (void)typeOf(typer,scope,expr->b,NULL,context);
            break;
        }
        if (form.name) {
            int tests = 0;
            type = typeCaseComparison(typer,scope,expr,form,left,context,&tests);
            if (tests) break;
        }
        RangeNode *named = !rightFirst ? namedType(typer,scope,expr->b) : NULL;
        if (named && macroUnion(left)) { type = typeTypeTest(typer,scope,expr,left,named,context); break; }
        // `member = Derived` tests a graph node's kind. Other names remain
        // ordinary declaration values, e.g. `parameter.type = Int`.
        if (named && isMacroType(left) && graphConstruct(typer,named) && appliesMacro(named,left->resolvedDeclaration)) {
            finding(typer,expr->b)->resolvedDeclaration = named;
            finding(typer,expr)->resolvedDeclaration = named;
            if (same(op,"=") && narrowablePath(typer->key,expr->a))
                pushNarrowed(typer,expr->a,NULL,ownSpecialization(typer,named));
            type = typer->booleanType;
            break;
        }
        if (named && left && !typer->macro && !typer->arguments && !deferredType(typer,left)) {
            char l[160]; describeType(l,sizeof(l),left);
            typeError(typer,expr->b,"'%s' names a type; '%s' tests which type a value holds only on a value of a macro "
                      "type, and this one is %s",named->name,op,l);
            break;
        }
        if (!rightFirst) right = typeOf(typer,scope,expr->b,deferredType(typer,left) ? NULL : left,context);
        if (!left || !right) break;
        // `=` gives Bool: the built-in structural comparison, or the type's equality function.
        if (deferredType(typer,left) || deferredType(typer,right)) { type = typer->booleanType; break; }
        if (left != right) {
            // A kind's value compares with a value of a macro type it applies,
            // `maybe = 5` with the present case holding 5, and `fruit = apple`
            // with the case holding the apple.
            if (converts(left,right)) right = left;
            else if (converts(right,left)) left = right;
            else if (wrappingCase(typer,left,right)) { coerce(typer,expr->b,left,right,"operand"); right = left; }
            else if (wrappingCase(typer,right,left)) { coerce(typer,expr->a,right,left,"operand"); left = right; }
        }
        if (left != right) {
            char l[160], r[160]; describeType(l,sizeof(l),left); describeType(r,sizeof(r),right);
            typeError(typer,expr,"operator '%s' requires matching types; found %s and %s",op,l,r);
            break;
        }
        noteEquality(typer,left,expr);
        type = typer->booleanType;
        break;
    }
    default: break; /* unsupported forms are reported already */
    }
    finding(typer,expr)->type = type;
    return type;
}

static void typeBlock(Typer *, SourceScope *, RangeNode *, RangeNode *, RangeNode *);
static RangeNode *typeSwitch(Typer *, SourceScope *, RangeNode *, RangeNode *, RangeNode *, RangeNode *);

/* Whether a type has no values: an enum without cases, such as Never. The
 * rule is structural; C names no such type. */
int uninhabited(const RangeNode *type)
{
    if (!type || type->kind != RangeNodeSpecialization || type->resolvedDeclaration->kind != RangeNodeEnum) return 0;
    for (size_t i = 0; i < type->resolvedDeclaration->itemCount; ++i)
        if (type->resolvedDeclaration->items[i]->kind == RangeNodeEnumCase) return 0;
    return 1;
}

/* Whether a call never returns, as typing under `key` found it: its result
 * type has no values to return, as diagnostic's Never has none. */
static int diverges(RangeNode *key, RangeNode *call)
{
    return call && call->kind == RangeNodeCall && uninhabited(found(key,call)->type);
}

/* Whether control cannot reach the end of `node`: it returns, breaks, or
 * continues on every path, or calls a function that never returns. `break`
 * and `continue` leave the innermost loop; a branch is never their target. A
 * loop nested here ends its own breaks, so they do not leave `node`. */
static int coveredRun(Typer *, RangeNode *, size_t, int, char *, size_t);
static int leavingBranch(Typer *, RangeNode *, RangeNode *, int);

/* Whether a `break` in `node` leaves the loop around it: one inside a
 * nested loop leaves that loop, and none leaves a closure. */
static int breaksOut(const RangeNode *node)
{
    if (!node) return 0;
    switch (node->kind) {
    case RangeNodeBreak: return 1;
    case RangeNodeWhile: case RangeNodeFor: case RangeNodeClosure: return 0;
    default: break;
    }
    if (breaksOut(node->a) || breaksOut(node->b) || breaksOut(node->c)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (breaksOut(node->items[i])) return 1;
    return 0;
}

/* A condition that always holds: the literal word of the condition type's
 * true case, its case of tag 1. */
static int alwaysHolds(Typer *typer, RangeNode *condition)
{
    if (!literalWord(condition) || !typer->boolean || !condition->name) return 0;
    RangeNode *held = found(typer->key,condition)->type;
    if (!held || held->resolvedDeclaration != typer->boolean) return 0;
    RangeNode *yes = enumCase(typer->boolean,condition->name);
    return yes && yes->integer == 1;
}

/* The declarations `node` reads: each name it resolves to one. */
static size_t conditionReads(Typer *typer, RangeNode *node, RangeNode **reads, size_t count, size_t capacity)
{
    if (!node) return count;
    if (node->kind == RangeNodeName) {
        RangeNode *declaration = found(typer->key,node)->resolvedDeclaration;
        if (declaration && count < capacity) reads[count++] = declaration;
    }
    count = conditionReads(typer,node->a,reads,count,capacity);
    count = conditionReads(typer,node->b,reads,count,capacity);
    count = conditionReads(typer,node->c,reads,count,capacity);
    for (size_t i = 0; i < node->itemCount; ++i) count = conditionReads(typer,node->items[i],reads,count,capacity);
    return count;
}

/* Whether `node` may change something in `reads`: it writes a path rooted at
 * one, or passes one to a binding with $, or calls anything, since a call
 * may write what it is given, its receiver's state, or a binding it holds. */
static int writesAny(Typer *typer, RangeNode *node, RangeNode **reads, size_t count)
{
    if (!node) return 0;
    if (node->kind == RangeNodeCall) return 1;
    if (node->kind == RangeNodeAssign || node->kind == RangeNodeBindingArgument) {
        RangeNode *root = node->a;
        while (root && root->kind == RangeNodeMemberAccess) root = root->a;
        RangeNode *declaration = root && root->kind == RangeNodeName ? found(typer->key,root)->resolvedDeclaration : NULL;
        for (size_t i = 0; i < count; ++i) if (!declaration || reads[i] == declaration) return 1;
    }
    if (writesAny(typer,node->a,reads,count) || writesAny(typer,node->b,reads,count) || writesAny(typer,node->c,reads,count)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (writesAny(typer,node->items[i],reads,count)) return 1;
    return 0;
}

/* Whether running `body` may change what `condition` reads. Conservative: a
 * call anywhere in the body counts as a change. The never-ending loop
 * warning asks it; a loop that runs again only when its body changed what
 * its condition reads would too. */
static int bodyWritesCondition(Typer *typer, RangeNode *condition, RangeNode *body)
{
    RangeNode *reads[64];
    size_t count = conditionReads(typer,condition,reads,0,sizeof(reads) / sizeof(*reads));
    if (count == sizeof(reads) / sizeof(*reads)) return 1;
    return writesAny(typer,body,reads,count);
}

/* Whether a return is written anywhere in `node`, outside closures. */
static int returnsInside(const RangeNode *node)
{
    if (!node || node->kind == RangeNodeClosure) return 0;
    if (node->kind == RangeNodeReturn) return 1;
    if (returnsInside(node->a) || returnsInside(node->b) || returnsInside(node->c)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (returnsInside(node->items[i])) return 1;
    return 0;
}

/* A path may carry on, leave without continuing here, or end in an
 * uninhabited type. Completeness and result inference ask the same
 * question, including which statements can actually reach the end. */
typedef struct { int leaves; RangeNode *never; } OutcomeFlow;

static OutcomeFlow outcomeFlow(Typer *typer, RangeNode *key, RangeNode *node, int breaking)
{
    OutcomeFlow next = {0}, leave = {.leaves=1};
    if (!node) return next;
    switch (node->kind) {
    case RangeNodeReturn: return leave;
    // A loop whose condition always holds, with no break out of it, ends
    // only by leaving the function.
    case RangeNodeWhile: return node->a && alwaysHolds(typer,node->a) && !breaksOut(node->b) ? leave : next;
    case RangeNodeBreak: case RangeNodeContinue: return breaking ? leave : next;
    case RangeNodeBlock:
        for (size_t i = 0; i < node->itemCount; ++i) {
            OutcomeFlow step = outcomeFlow(typer,key,node->items[i],breaking);
            if (step.leaves) return step;
            // Branches in a row that each leave, and whose case tests cover every case, leave together.
            if (key == typer->key && leavingBranch(typer,key,node->items[i],breaking)
                && (!i || !leavingBranch(typer,key,node->items[i - 1],breaking)) && coveredRun(typer,node,i,breaking,NULL,0)) return leave;
        }
        return next;
    case RangeNodeSwitch:
        if (!node->itemCount) return next;
        for (size_t i = 0; i < node->itemCount; ++i) {
            RangeNode *entry = node->items[i];
            OutcomeFlow arm = outcomeFlow(typer,key,entry->a ? entry->a : entry->b,breaking);
            if (!arm.leaves) return next;
            if (!i) leave.never = arm.never;
            else if (!arm.never) leave.never = NULL;
        }
        return leave;
    case RangeNodeExpressionStatement: case RangeNodeCall: {
        RangeNode *call = node->kind == RangeNodeCall ? node : node->a;
        if (!diverges(key,call)) return next;
        leave.never = found(key,call)->type;
        return leave;
    }
    default: return next;
    }
}

static int exits(Typer *typer, RangeNode *key, RangeNode *node, int breaking)
{
    return outcomeFlow(typer,key,node,breaking).leaves;
}

/* The function a construct or enum declares with @iteration, which `for … in`
 * calls; *count is how many it declares. The role, not a name, selects it. */
RangeNode *iterationFunction(const RangeNode *declaration, size_t *count)
{
    RangeNode *found = NULL;
    *count = 0;
    if (declaration && (declaration->kind == RangeNodeConstruct || declaration->kind == RangeNodeEnum))
        for (size_t i = 0; i < declaration->itemCount; ++i)
            if (declaration->items[i]->kind == RangeNodeFunction && appliesBuiltin(declaration->items[i],BuiltinIteration)) {
                found = declaration->items[i];
                ++*count;
            }
    return found;
}

/* A method's parameter's type, or its result's without one, in `view`, a
 * specialization of its owner: what a call on that receiver sees. */
static RangeNode *signatureType(Typer *typer, RangeNode *function, RangeNode *parameter, RangeNode *view)
{
    SourceScope ownerScope = {.owner=view->resolvedDeclaration}, scope = {.owner=function,.parent=&ownerScope};
    if (parameter) return declaredTypeIn(typer,&scope,parameter,view);
    return callResult(typer,&scope,function,view,function);
}

/* The @iteration law, checked in C: a type declares at most one such function,
 * and, in `view`, each specialization of the type, it takes one Int position
 * and returns an optional (the enum applying @optional), absent past the
 * end. The count is checked once, in the declaration's own typing. */
static void checkIteration(Typer *typer, RangeNode *declaration, RangeNode *view)
{
    size_t count = 0;
    RangeNode *function = iterationFunction(declaration,&count);
    if (count > 1 && !typer->key)
        typeError(typer,declaration,"%s '%s' declares %zu @iteration functions; a type declares exactly one",
            rangeNodeKindName(declaration->kind),declaration->name,count);
    if (count != 1 || !view) return;
    RangeNode *integer = typer->integer ? specialize(typer,NULL,typer->integer,NULL,NULL,typer->integer) : NULL;
    RangeNode *output = signatureType(typer,function,NULL,view);
    int position = function->itemCount == 1 && integer && signatureType(typer,function,function->items[0],view) == integer;
    int optional = isEnum(output) && appliesBuiltin(output->resolvedDeclaration,BuiltinOptional);
    if (!position || !optional)
        typeError(typer,function,"@iteration function '%s' of '%s' must take one Int position and return an optional, as in function next { let at: Int;  … return Element?.absent }",
            function->name,declaration->name);
}

/* The @insertion law, checked in C: a type declares at most one such function,
 * and it takes one element and adds it. When the type also declares an
 * @iteration function, the element is the type that function yields in
 * `view`, each specialization of the type. */
static void checkInsertion(Typer *typer, RangeNode *declaration, RangeNode *view)
{
    size_t count = 0;
    RangeNode *function = insertionFunction(declaration,&count);
    if (count > 1 && !typer->key)
        typeError(typer,declaration,"%s '%s' declares %zu @insertion functions; a type declares at most one",
            rangeNodeKindName(declaration->kind),declaration->name,count);
    if (count != 1 || !view) return;
    RangeNode *iteration = iterationFunction(declaration,&count);
    RangeNode *yields = count == 1 ? signatureType(typer,iteration,NULL,view) : NULL;
    RangeNode *element = yields ? optionalWrapped(typer,yields,NULL) : NULL;
    if (function->itemCount != 1 || (element && signatureType(typer,function,function->items[0],view) != element)) {
        char t[160] = "one element";
        if (element) { char e[140]; describeType(e,sizeof(e),element); snprintf(t,sizeof(t),"one %s, the element its @iteration function yields",e); }
        typeError(typer,function,"@insertion function '%s' of '%s' must take %s",function->name,declaration->name,t);
    }
}

static void typeStatementOnly(Typer *, SourceScope *, RangeNode *, RangeNode *, RangeNode *);

/* The forms of a return noted while a function's returns decide its result:
 * a value typed alone, a literal typed alone, `.case`, a value that reads the
 * function's own result, and `return` without a value. */
enum { ReturnTyped, ReturnLiteral, ReturnCase, ReturnDependent, ReturnBare };
static int decideResult(Typer *, RangeNode *, RangeNode *, size_t, RangeNode **, RangeNode **, RangeNode *, int);

/* A statement's case tests narrow nothing beyond it. */
static void typeStatement(Typer *typer, SourceScope *scope, RangeNode *node, RangeNode *context, RangeNode *output)
{
    size_t mark = typer->narrowedCount;
    typeStatementOnly(typer,scope,node,context,output);
    typer->narrowedCount = mark;
    // A local is declared once its statement is typed: later ones may read it.
    if (node && (node->kind == RangeNodeLet || node->kind == RangeNodeState || node->kind == RangeNodeDerived))
        finding(typer,node)->found |= RangeFlagTyped;
}

/* `let gave: change(1)` calls the closure a function is given as `change`. */
static int callsClosure(Typer *typer, SourceScope *scope, RangeNode *node)
{
    RangeNode *value = sourceLookup(typer->report,scope,node->typeName,0);
    return value && value->kind == RangeNodeParameter && isFunctionType(found(typer->key,value)->type);
}

/* `let r: step(x: 1)` calls a function: the call, over the written
 * arguments, is the value typing records beside the declaration. */
static RangeNode *typeInitializerCall(Typer *typer, SourceScope *scope, RangeNode *node, RangeNode *context)
{
    RangeNode *callee = rangeNodeCreate(typer->report->arena,RangeNodeName,node->path,node->line,node->column);
    callee->name = node->typeName;
    callee->generics = node->generics;
    RangeNode *call = rangeNodeCreate(typer->report->arena,RangeNodeCall,node->path,node->line,node->column);
    call->a = callee;
    for (size_t i = 0; i < node->itemCount; ++i) rangeNodeAppend(typer->report->arena,call,node->items[i]);
    finding(typer,node)->lowered = call;
    return typeOf(typer,scope,call,NULL,context);
}

/* `@main { let words: Array<String>  … }`: a top line of the entry block
 * that states a type alone is its open slot, as a function's is. What
 * starts the program fills it with what it was started with: the call
 * `arguments()`, recorded beside the declaration as its value. */
static int entrySlot(Typer *typer, SourceScope *scope, RangeNode *node, RangeNode *context)
{
    if (!typer->entryBlock || node->kind != RangeNodeLet || !node->typeName || (node->flags & RangeFlagApplication)
        || !memberOf(typer->entryBlock,node) || declarationValue(typer->key,node) || optionalWithoutValue(node)) return 0;
    RangeNode *declared = found(typer->key,node)->type;
    if (typer->entrySlot && typer->entrySlot != node) {
        typeError(typer,node,"the entry block has one open slot, what the program was started with; '%s' is its second",node->name);
        return 1;
    }
    typer->entrySlot = node;
    RangeNode *callee = rangeNodeCreate(typer->report->arena,RangeNodeName,node->path,node->line,node->column);
    callee->name = "arguments";
    if (!lookupFunction(typer->report,scope,callee->name)) {
        typeError(typer,node,"the entry block's open slot '%s' is given what the program was started with, and the loaded sources "
                  "declare no 'arguments' that gives it",node->name);
        return 1;
    }
    RangeNode *call = rangeNodeCreate(typer->report->arena,RangeNodeCall,node->path,node->line,node->column);
    call->a = callee;
    finding(typer,node)->lowered = call;
    RangeNode *given = typeOf(typer,scope,call,NULL,context);
    if (given && declared && given != declared) {
        char gives[160], written[160];
        describeType(gives,sizeof(gives),given); describeType(written,sizeof(written),declared);
        if (strcmp(gives,written))
            typeError(typer,node,"the entry block's open slot '%s' is given what the program was started with, %s; it is written %s",
                      node->name,gives,written);
    }
    return 1;
}

static void typeStatementOnly(Typer *typer, SourceScope *scope, RangeNode *node, RangeNode *context, RangeNode *output)
{
    if (!node) return;
    switch (node->kind) {
    case RangeNodeBlock: typeBlock(typer,scope,node,context,output); break;
    case RangeNodeLet: case RangeNodeState: case RangeNodeDerived:
        if (node->typeName && (node->flags & RangeFlagApplication)) {
            // `let r: step(x: 1)` calls a function; a construct here is construction.
            if (!callsClosure(typer,scope,node) && !lookupFunction(typer->report,scope,node->typeName)
                && !importedFunction(typer->report,node->path,node->typeName)) {
                finding(typer,node)->type = typeConstruction(typer,scope,node,node->typeName,node->generics,node->flags,node->items,node->itemCount,context);
                break;
            }
            finding(typer,node)->type = typeInitializerCall(typer,scope,node,context);
            if (!found(typer->key,node)->type) {
                char what[160]; snprintf(what,sizeof(what),"'%s'",node->name);
                (void)givesNothing(typer,found(typer->key,node)->lowered,NULL,what);
            }
            break;
        }
        finding(typer,node)->type = declaredType(typer,scope,node,context);
        if (entrySlot(typer,scope,node,context)) break;
        // A local names a value: `let v: Int` alone states a type, and only a
        // construct's member may leave its value to construction.
        if ((node->typeName || (found(typer->key,node)->found & RangeFlagRequired)) && !(node->flags & RangeFlagApplication)
            && !declarationValue(typer->key,node) && !optionalWithoutValue(node))
            typeError(typer,node,node->kind == RangeNodeDerived ? "derived '%s' needs the expression it is computed from"
                      : "'%s' needs an initial value",node->name);
        break;
    case RangeNodeAssign: {
        RangeNode *target = node->a;
        if (target && target->kind == RangeNodeMemberAccess) {
            // `p.x: 5` changes a state member of a state value.
            RangeNode *expected = typeOf(typer,scope,target,NULL,context);
            RangeNode *member = found(typer->key,target)->resolvedDeclaration, *root = target;
            if (member && member->kind == RangeNodeDerived) {
                typeError(typer,node,"'%s' is derived from other values; it is not assigned",member->name);
                break;
            }
            // A binding along the way writes its owner's state: what holds the binding is not changed.
            for (;;) {
                RangeNode *through = found(typer->key,root)->resolvedDeclaration;
                if (bindingInput(through)) break;
                if ((root->kind == RangeNodeMemberAccess || root->kind == RangeNodeName) && through && through->kind != RangeNodeState)
                    typeError(typer,node,"cannot assign through %s '%s'",rangeNodeKindName(through->kind),root->name);
                if (root->kind != RangeNodeMemberAccess) break;
                root = root->a;
            }
            // What is assigned is a place: a state, or members from one. A call gives a value, which is no place.
            if (root->kind != RangeNodeName && root->kind != RangeNodeMemberAccess && expected)
                typeError(typer,node,"'%s' is assigned in a value a call gave, which nothing keeps: assign to a state, or to "
                          "members from one",target->name);
            if (member) {
                RangeNode *actual = typeOf(typer,scope,node->b,expected,context);
                char what[160]; snprintf(what,sizeof(what),"assignment to '%s'",member->name);
                coerce(typer,node->b,expected,actual,what);
            }
            break;
        }
        if (!target || target->kind != RangeNodeName) { sourceDiagnostic(typer->report,node,0,"not-implemented","assignment to this target is not implemented"); break; }
        RangeNode *declaration = sourceLookup(typer->report,scope,target->name,0);
        finding(typer,target)->resolvedDeclaration = declaration;
        if (!declaration) break;
        // Its value would be typed to know its type, and this is within it.
        if (declaredLater(typer->key,scope,declaration)) { typeError(typer,node,"'%s' is assigned before its declaration",target->name); break; }
        if (declaration->kind == RangeNodeDerived) { typeError(typer,node,"'%s' is derived from other values; it is not assigned",target->name); break; }
        // A binding writes the state its owner passed.
        if (declaration->kind != RangeNodeState && !bindingInput(declaration)) {
            typeError(typer,node,"cannot assign to %s '%s'",rangeNodeKindName(declaration->kind),target->name);
            break;
        }
        // The state's type was computed where it was declared; an assignment does not re-derive it.
        RangeNode *expected = found(typer->key,declaration)->type ? found(typer->key,declaration)->type : declaredTypeIn(typer,scope,declaration,context);
        RangeNode *actual = typeOf(typer,scope,node->b,expected,context);
        char what[160]; snprintf(what,sizeof(what),"assignment to '%s'",target->name);
        coerce(typer,node->b,expected,actual,what);
        break;
    }
    case RangeNodeWhile: {
        // A while without a condition is the loop `for … in` is written as; it ends at break.
        // A written one is a condition followed by a block: it runs while
        // the condition holds.
        int holds = node->a != NULL;
        if (node->a) {
            RangeNode *condition = typeOf(typer,scope,node->a,typer->booleanType,context);
            holds = condition == typer->booleanType;
            if (condition && typer->booleanType && condition != typer->booleanType && !deferredType(typer,condition)
                && !converts(typer->booleanType,condition)) {
                char got[160]; describeType(got,sizeof(got),condition);
                typeError(typer,node->a,"a value followed by a block runs the block while the value holds, so it is Bool; "
                          "found %s. A closure passed to a call names its parameters first, as in { x in … }",got);
            }
        }
        typer->loops += 1;
        typeStatement(typer,scope,node->b,context,output);
        typer->loops -= 1;
        if (holds && !breaksOut(node->b) && !returnsInside(node->b) && !bodyWritesCondition(typer,node->a,node->b))
            sourceDiagnostic(typer->report,node->a,1,"loop","this loop never ends: its block changes nothing its condition reads, "
                             "and nothing in it leaves; related: '->' runs its action once, when the condition holds");
        break;
    }
    case RangeNodeFor: {
        // The sequence is typed first: its type's @iteration function is the
        // member the loop calls, its one argument the position.
        RangeNode *loop = node->a;
        if (!loop || loop->itemCount != 3) break;
        SourceScope body = {.owner=loop,.parent=scope};
        RangeNode *sequence = loop->items[0];
        typeStatement(typer,&body,sequence,context,output);
        RangeNode *type = found(typer->key,sequence)->type;
        if (!type) break;
        size_t count = 0;
        RangeNode *function = type->kind == RangeNodeSpecialization ? iterationFunction(type->resolvedDeclaration,&count) : NULL;
        if (count != 1) {
            char t[160]; describeType(t,sizeof(t),type);
            if (count) typeError(typer,rangeNodeRHS(sequence),"'for … in' needs one @iteration function; %s declares %zu",t,count);
            else typeError(typer,rangeNodeRHS(sequence),"'for … in' cannot iterate %s: it declares no @iteration function",t);
            break;
        }
        RangeNode *next = loop->items[2]->b->items[0]->a; /* the subject of the switch over the next element */
        finding(typer,next->a)->resolvedDeclaration = function;
        typeStatement(typer,&body,loop->items[1],context,output);
        typeStatement(typer,&body,loop->items[2],context,output);
        break;
    }
    case RangeNodeBreak: case RangeNodeContinue:
        if (!typer->loops)
            typeError(typer,node,"'%s' is only allowed inside a loop%s",node->kind == RangeNodeBreak ? "break" : "continue",
                      typer->closures ? "; a closure's body does not leave a loop around the closure" : "");
        break;
    case RangeNodeReturn:
        if (!output && typer->inferring == 2) {
            // A function's body typed to find what its returns give: a
            // literal takes the others' type, or its own default where no
            // other return gives one, and a `.case` takes the others' enum,
            // so neither decides alone and both are typed once the result is
            // known; a return that reads the function's own result decides
            // nothing.
            RangeNode *value = node->a, *actual = NULL;
            int form = ReturnBare;
            int pending = typer->pending;
            typer->pending = 0;
            RangeNode *named = value && value->kind == RangeNodeCall ? value->a : value;
            if (named && named->kind == RangeNodeCase && !literalWord(named)) form = ReturnCase;
            else if (value && (isLiteral(value) || (value->kind == RangeNodeUnary && same(value->name,"-") && value->a && isLiteral(value->a))))
                form = ReturnLiteral;
            else if (value) {
                actual = typeOf(typer,scope,value,NULL,context);
                form = !actual && typer->pending ? ReturnDependent : ReturnTyped;
            }
            typer->pending = pending || typer->pending;
            if (typer->returnCount == typer->returnCapacity) {
                typer->returnCapacity = typer->returnCapacity ? typer->returnCapacity * 2 : 16;
                void *grown = rangeArenaAllocate(typer->report->arena,typer->returnCapacity * sizeof(*typer->returns));
                if (typer->returnCount) memcpy(grown,typer->returns,typer->returnCount * sizeof(*typer->returns));
                typer->returns = grown;
            }
            typer->returns[typer->returnCount].at = node;
            typer->returns[typer->returnCount].path = typer->path;
            typer->returns[typer->returnCount].type = actual;
            typer->returns[typer->returnCount].form = form;
            typer->returns[typer->returnCount].scope = NULL;
            typer->returns[typer->returnCount].narrowingCount = 0;
            if (form == ReturnCase || form == ReturnLiteral) {
                // Kept for typing it once the result is known.
                RangeArena *arena = typer->report->arena;
                SourceScope **link = &typer->returns[typer->returnCount].scope;
                for (SourceScope *at = scope; at; at = at->parent, link = &(*link)->parent) {
                    *link = rangeArenaAllocate(arena,sizeof(**link));
                    **link = *at;
                }
                size_t count = typer->narrowedCount - typer->narrowedFloor;
                RangeNode **kept = rangeArenaAllocate(arena,(3 * count ? 3 * count : 1) * sizeof(*kept));
                for (size_t i = 0; i < count; ++i) {
                    kept[3 * i] = typer->narrowed[typer->narrowedFloor + i].path;
                    kept[3 * i + 1] = typer->narrowed[typer->narrowedFloor + i].entry;
                    kept[3 * i + 2] = typer->narrowed[typer->narrowedFloor + i].type;
                }
                typer->returns[typer->returnCount].narrowings = kept;
                typer->returns[typer->returnCount].narrowingCount = count;
            }
            ++typer->returnCount;
            break;
        }
        if (!output && typer->inferring == 1) {
            // A closure whose result is inferred: its first return decides it.
            if (!node->a) { typeError(typer,node,"return a value: the result of this closure is not known"); break; }
            RangeNode *actual = typeOf(typer,scope,node->a,typer->inferred,context);
            if (!typer->inferred) typer->inferred = actual;
            else coerce(typer,node->a,typer->inferred,actual,"return");
            break;
        }
        if (output) {
            if (!node->a && unitType(typer,output)) break; /* a unit result, such as Void, needs no value */
            if (!node->a) { char t[160]; describeType(t,sizeof(t),output); typeError(typer,node,"return requires %s",t); break; }
            coerce(typer,node->a,output,typeOf(typer,scope,node->a,output,context),"return");
        } else if (node->a) {
            // `return print(…)`: a call that gives nothing leaves with nothing.
            size_t errors = typer->report->errors;
            RangeNode *given = typeOf(typer,scope,node->a,NULL,context);
            if ((given || node->a->kind != RangeNodeCall) && typer->report->errors == errors)
                typeError(typer,node,"this function returns no value");
        }
        break;
    case RangeNodeSwitch:
        (void)typeSwitch(typer,scope,node,NULL,context,output);
        break;
    case RangeNodeExpressionStatement:
        if (node->a) (void)typeOf(typer,scope,node->a,NULL,context);
        if (node->a && node->integer == 1)
            sourceDiagnostic(typer->report,node->a,1,"unused","this value is used by nothing; related: after '->' a value is "
                             "the outcome, as in n > 10 -> \"big\", and a block given as a value yields one");
        break;
    default: break; /* declarations, and forms reported as not implemented */
    }
}

/* ---- patterns ----
 * In a block given as a value, a branch, or the last line, that no earlier
 * branch leaves anything for is an error. Coverage is the usefulness of a pattern
 * vector over the rows before it (Maranget's algorithm), one column per
 * subject: an enum case splits a column into its payload fields; rows with a
 * guard cover nothing for the rows after them. */

static int patternWild(const RangeNode *pattern)
{
    return !pattern || pattern->integer == RangePatternAny || pattern->integer == RangePatternBind;
}

static RangeNode *patternCase(RangeNode *key, RangeNode *pattern)
{
    return pattern && pattern->integer == RangePatternCase ? found(key,pattern)->resolvedDeclaration : NULL;
}

static RangeNode *patternField(const RangeNode *pattern, size_t index)
{
    return pattern && (pattern->flags & RangeFlagApplication) && index < pattern->itemCount ? pattern->items[index]->a : NULL;
}

/* Rows and the vector specialized to one case: its payload fields replace the column. */
static int usefulCase(Typer *typer, RangeNode ***rows, size_t count, RangeNode **q, RangeNode **types, size_t width,
                      RangeNode *entry, int openMacros)
{
    RangeArena *arena = typer->report->arena;
    size_t arity = entry->itemCount, w = arity + width - 1;
    RangeNode **ntypes = rangeArenaAllocate(arena,(w ? w : 1) * sizeof(*ntypes));
    for (size_t i = 0; i < arity; ++i) ntypes[i] = memberTypeIn(typer,types[0],entry->items[i]);
    for (size_t i = 1; i < width; ++i) ntypes[arity + i - 1] = types[i];
    RangeNode ***nrows = rangeArenaAllocate(arena,(count ? count : 1) * sizeof(*nrows));
    size_t n = 0;
    for (size_t r = 0; r <= count; ++r) {
        RangeNode **source = r < count ? rows[r] : q;
        if (r < count && !patternWild(source[0]) && patternCase(typer->key,source[0]) != entry) continue;
        RangeNode **row = rangeArenaAllocate(arena,(w ? w : 1) * sizeof(*row));
        for (size_t i = 0; i < arity; ++i) row[i] = patternWild(source[0]) ? NULL : patternField(source[0],i);
        for (size_t i = 1; i < width; ++i) row[arity + i - 1] = source[i];
        if (r < count) nrows[n++] = row; else q = row;
    }
    return useful(typer,nrows,n,q,ntypes,w,openMacros);
}

static int useful(Typer *typer, RangeNode ***rows, size_t count, RangeNode **q, RangeNode **types, size_t width, int openMacros)
{
    if (!width) return count == 0;
    RangeArena *arena = typer->report->arena;
    RangeNode *head = q[0], *type = types[0];
    if (head && head->integer == RangePatternCase) {
        RangeNode *entry = patternCase(typer->key,head);
        return entry ? usefulCase(typer,rows,count,q,types,width,entry,openMacros) : 1;
    }
    RangeNode ***rest = rangeArenaAllocate(arena,(count ? count : 1) * sizeof(*rest));
    size_t n = 0;
    // A library's fallback remains reachable when another project adds a
    // type applying the macro. Exhaustiveness checks use the actual project.
    if (isEnum(type) && !(openMacros && macroUnion(type))) {
        RangeNode *declaration = type->resolvedDeclaration;
        int complete = 1;
        size_t cases = 0;
        for (size_t i = 0; i < declaration->itemCount; ++i) {
            RangeNode *entry = declaration->items[i];
            if (entry->kind != RangeNodeEnumCase) continue;
            ++cases;
            int found = 0;
            for (size_t r = 0; r < count && !found; ++r) found = patternCase(typer->key,rows[r][0]) == entry;
            if (!found) complete = 0;
        }
        if (!cases) return 0; /* no value to match */
        if (complete) {
            for (size_t i = 0; i < declaration->itemCount; ++i)
                if (declaration->items[i]->kind == RangeNodeEnumCase
                    && usefulCase(typer,rows,count,q,types,width,declaration->items[i],openMacros)) return 1;
            return 0;
        }
    }
    for (size_t r = 0; r < count; ++r) if (patternWild(rows[r][0])) rest[n++] = rows[r] + 1;
    return useful(typer,rest,n,q + 1,types + 1,width - 1,openMacros);
}

/* `light = .red -> return "stop"`: a branch written as a statement whose
 * action leaves whenever its condition holds. */
static int leavingBranch(Typer *typer, RangeNode *key, RangeNode *node, int breaking)
{
    return node && node->kind == RangeNodeSwitch && !(node->flags & RangeFlagValue) && node->itemCount == 2
        && (node->items[1]->flags & RangeFlagImplicit) && node->items[0]->itemCount
        && exits(typer,key,node->items[0]->b,breaking);
}

/* A subject as it is written: `light`, `box.light`. */
static size_t pathText(const RangeNode *path, char *text, size_t size)
{
    size_t used = path && path->kind == RangeNodeMemberAccess ? pathText(path->a,text,size) : 0;
    if (used && used + 1 < size) text[used++] = '.';
    if (used < size) used += (size_t)snprintf(text + used,size - used,"%s",path && path->name ? path->name : "_");
    return used < size ? used : size - 1;
}

/* The combinations of the subjects' cases that no row covers, written into
 * missing as '.yellow', or with several subjects as 'a = .on & b = .off'. */
static void patternMissing(Typer *typer, RangeNode ***rows, size_t count, RangeNode **types, RangeNode **subjects, size_t width,
                           char *missing, size_t size)
{
    RangeArena *arena = typer->report->arena;
    size_t *index = rangeArenaAllocate(arena,width * sizeof(*index)), found = 0, length = 0;
    RangeNode **q = rangeArenaAllocate(arena,width * sizeof(*q));
    for (size_t k = 0; k < width; ++k) index[k] = 0;
    *missing = '\0';
    for (size_t tried = 0; tried < 4096; ++tried) {
        int valid = 1;
        for (size_t k = 0; k < width; ++k) {
            RangeNode *cases = isEnum(types[k]) ? types[k]->resolvedDeclaration : NULL;
            q[k] = NULL;
            if (!cases) continue;
            size_t seen = 0;
            for (size_t i = 0; i < cases->itemCount && !q[k]; ++i)
                if (cases->items[i]->kind == RangeNodeEnumCase && seen++ == index[k]) {
                    q[k] = rangeNodeCreate(arena,RangeNodePattern,cases->path,cases->line,cases->column);
                    q[k]->integer = RangePatternCase;
                    q[k]->name = cases->items[i]->name;
                    q[k]->resolvedDeclaration = cases->items[i];
                }
            if (!q[k]) valid = 0;
        }
        if (valid && useful(typer,rows,count,q,types,width,0)) {
            char text[256]; size_t used = 0;
            for (size_t k = 0, written = 0; k < width; ++k) {
                if (!q[k]) continue;
                if (written++) used += (size_t)snprintf(text + used,sizeof(text) > used ? sizeof(text) - used : 0," & ");
                if (width > 1 && used < sizeof(text)) {
                    used += pathText(subjects[k],text + used,sizeof(text) - used);
                    used += (size_t)snprintf(text + used,sizeof(text) > used ? sizeof(text) - used : 0," = ");
                }
                used += (size_t)snprintf(text + used,sizeof(text) > used ? sizeof(text) - used : 0,".%s",q[k]->name);
            }
            if (used && length + strlen(text) + 8 < size)
                length += (size_t)snprintf(missing + length,size - length,"%s'%s'",found ? ", " : "",text);
            ++found;
        }
        // The next combination: the last subject's case advances first.
        size_t k = width;
        for (;;) {
            if (k == 0) return;
            --k;
            RangeNode *cases = isEnum(types[k]) ? types[k]->resolvedDeclaration : NULL;
            size_t total = 0;
            for (size_t i = 0; cases && i < cases->itemCount; ++i) total += cases->items[i]->kind == RangeNodeEnumCase;
            if (index[k] + 1 < total) { ++index[k]; break; }
            index[k] = 0;
        }
    }
}

/* Consecutive branches that leave have the same alternatives as a value block. */
static RangeNode leavingRun(RangeArena *arena, RangeNode *block, size_t start, size_t end, RangeNode *fallback)
{
    RangeNode run = {.kind=RangeNodeSwitch,.itemCount=end - start + (fallback != NULL)};
    run.items = rangeArenaAllocate(arena,run.itemCount * sizeof(*run.items));
    for (size_t i = start; i < end; ++i) run.items[i - start] = block->items[i]->items[0];
    if (fallback) {
        RangeNode *entry = rangeNodeCreate(arena,RangeNodeSwitchCase,fallback->path,fallback->line,fallback->column);
        entry->flags |= RangeFlagLiteral;
        run.items[end - start] = entry;
    }
    return run;
}

/* Whether the branches of `block` from `start` on that each leave cover
 * every value between them, so that nothing passes the last: their case
 * tests name every case of each subject they test. A condition that needs
 * anything else covers nothing. With `missing`, the combinations left over
 * are written there. */
static int coveredRun(Typer *typer, RangeNode *block, size_t start, int breaking, char *missing, size_t size)
{
    RangeArena *arena = typer->report->arena;
    size_t end = start;
    while (end < block->itemCount && leavingBranch(typer,typer->key,block->items[end],breaking)) ++end;
    if (missing) *missing = '\0';
    if (end == start) return 0;
    RangeNode run = leavingRun(arena,block,start,end,NULL);
    ConditionShape shape;
    conditionShape(arena,typer->key,&run,&shape);
    size_t width = shape.width, count = 0;
    if (!width) return 0;
    RangeNode **types = rangeArenaAllocate(arena,width * sizeof(*types)), **wild = rangeArenaAllocate(arena,width * sizeof(*wild));
    RangeNode ***rows = rangeArenaAllocate(arena,(shape.count ? shape.count : 1) * sizeof(*rows));
    for (size_t k = 0; k < width; ++k) { types[k] = found(typer->key,shape.subjects[k])->type; wild[k] = NULL; }
    for (size_t i = 0; i < shape.count; ++i) if (!shape.guarded[i]) rows[count++] = shape.rows[i];
    if (!useful(typer,rows,count,wild,types,width,0)) return 1;
    if (missing) patternMissing(typer,rows,count,types,shape.subjects,width,missing,size);
    return 0;
}

static void typePattern(Typer *typer, SourceScope *scope, RangeNode *pattern, RangeNode *type, RangeNode *context)
{
    if (!pattern) return;
    finding(typer,pattern)->type = type;
    if (deferredType(typer,type)) {
        // Which cases the subject has is known at macro time: what the
        // pattern binds is known then too.
        if (pattern->integer == RangePatternBind) finding(typer,pattern->a)->type = type;
        else for (size_t i = 0; i < pattern->itemCount; ++i) typePattern(typer,scope,pattern->items[i]->a,type,context);
        return;
    }
    char t[160]; describeType(t,sizeof(t),type);
    switch (pattern->integer) {
    case RangePatternAny: return;
    case RangePatternBind: finding(typer,pattern->a)->type = type; return;
    case RangePatternCase: {
        // `.name` is always a case of the subject's type. The case `for … in`
        // writes without a name is the payload case of the @optional
        // declaration, whose payload is the element. `Type.name` is a case
        // of the type it writes, which must be the subject's.
        if (!type) return;
        if (pattern->b) {
            if (literalWord(pattern->b) && faceLiteral(type,literalRule(pattern->b->resolvedType))) return; /* each use tests it */
            RangeNode *written = caseFormType(typer,scope,pattern->b,type,context,pattern);
            if (!written) return;
            if (written != type) {
                char w[160]; describeType(w,sizeof(w),written);
                typeError(typer,pattern,"'%s.%s' is a case of %s; the subject is %s",w,pattern->name,w,t);
                return;
            }
        }
        RangeNode *entry = NULL;
        if (!pattern->name) {
            (void)optionalWrapped(typer,type,&entry);
            if (!entry) { typeError(typer,pattern,"'for … in' unwraps an optional element; found %s",t); return; }
        } else if (!isEnum(type)) {
            typeError(typer,pattern,"'.%s' matches an enum case, but the subject is %s",pattern->name,t);
            return;
        } else entry = namedCase(typer,type,pattern->name,pattern);
        if (!entry) return;
        finding(typer,pattern)->resolvedDeclaration = entry;
        if (!(pattern->flags & RangeFlagApplication)) return; /* `.value` matches any payload */
        if (!entry->itemCount) { typeError(typer,pattern,"case '%s' has no payload to match",entry->name); return; }
        if (pattern->itemCount != entry->itemCount) {
            typeError(typer,pattern,"case '%s' has %zu payload fields; the pattern matches %zu",entry->name,entry->itemCount,pattern->itemCount);
            return;
        }
        for (size_t i = 0; i < entry->itemCount; ++i) {
            RangeNode *argument = pattern->items[i], *field = entry->items[i];
            if (argument->name && !same(argument->name,field->name))
                typeError(typer,argument,"payload field %zu of '%s' is %s",i + 1,entry->name,
                          labeledField(field) ? field->name : "unlabeled");
            finding(typer,argument)->resolvedDeclaration = field;
            listMeaning(typer->report,argument,argument->name,field);
            typePattern(typer,scope,argument->a,memberTypeIn(typer,type,field),context);
        }
        return;
    }
    }
}

/* The type a block given as a value has, from its branches' values: the
 * first branch's, or the optional one branch's value promotes the others to. */
static RangeNode *armsType(Typer *typer, RangeNode *node, RangeNode *type, RangeNode *arm, RangeNode *actual)
{
    if (!type || !actual || type == actual) return type ? type : actual;
    if (deferredType(typer,type) || deferredType(typer,actual)) return typer->deferred;
    const char *what = "a branch of a block given as a value";
    if (wrappingCase(typer,type,actual)) {
        coerce(typer,arm,type,actual,what);
        return type;
    }
    if (wrappingCase(typer,actual,type)) {
        // An earlier branch's value is promoted to the optional this one yields.
        for (size_t i = 0; i < node->itemCount && node->items[i]->a != arm; ++i) {
            RangeNode *earlier = node->items[i]->a;
            if (earlier && (found(typer->key,earlier)->promoted ? found(typer->key,earlier)->promoted : found(typer->key,earlier)->type) == type)
                coerce(typer,earlier,actual,type,what);
        }
        return actual;
    }
    RangeNode *both = holdingBoth(typer,type,actual,arm);
    if (both) {
        // Each branch's value becomes one of the macro's values both are.
        for (size_t i = 0; i < node->itemCount && node->items[i]->a != arm; ++i) {
            RangeNode *earlier = node->items[i]->a;
            if (earlier && !found(typer->key,earlier)->promoted && found(typer->key,earlier)->type
                && wrappingCase(typer,both,found(typer->key,earlier)->type)) coerce(typer,earlier,both,found(typer->key,earlier)->type,what);
        }
        coerce(typer,arm,both,actual,what);
        return both;
    }
    char t[160], a[160]; describeType(t,sizeof(t),type); describeType(a,sizeof(a),actual);
    typeError(typer,arm,"the branches of a block given as a value yield one type; this one yields %s, an earlier one %s",a,t);
    return type;
}

/* A row's patterns, each typed with its subject's type. */
static void typeRow(Typer *typer, SourceScope *scope, RangeNode *row, RangeNode **types, size_t width, RangeNode *context)
{
    if (row->integer != RangePatternRow) { typePattern(typer,scope,row,types[0],context); return; }
    for (size_t k = 0; k < width && k < row->itemCount; ++k) typePattern(typer,scope,row->items[k],types[k],context);
}

/* A block of branches given as a value: every branch, and its last line,
 * must be reachable. */
static void typeConditionCoverage(Typer *typer, RangeNode *node)
{
    RangeArena *arena = typer->report->arena;
    ConditionShape shape;
    conditionShape(arena,typer->key,node,&shape);
    size_t width = shape.width;
    RangeNode **types = rangeArenaAllocate(arena,(width ? width : 1) * sizeof(*types));
    for (size_t k = 0; k < width; ++k) types[k] = found(typer->key,shape.subjects[k])->type;
    int *reached = rangeArenaAllocate(arena,(shape.count ? shape.count : 1) * sizeof(*reached));
    conditionCoverage(arena,typer,&shape,types,reached);
    RangeNode *reported = NULL;
    for (size_t i = 0; i < shape.count; ++i) {
        RangeNode *entry = shape.arms[i];
        if (reached[i] || (entry->flags & RangeFlagImplicit) || entry == reported) continue;
        reported = entry;
        if (entry->flags & RangeFlagLiteral) typeError(typer,entry,"the last line is never reached: the branches above match every value");
        else typeError(typer,entry->items[0]->b,"this condition is already handled by earlier branches");
    }
}

/* Inclusive intervals of representable values. Every single is exact
 * in a double. Keep infinities: overflow is a value, not a trap. */
typedef struct FloatBounds { double low, high; } FloatBounds;
typedef struct { long bits; double infinity; } FloatDomain;
static const FloatBounds unknownBounds = {-INFINITY,INFINITY};
enum { Less = 1, Equal = 2, Greater = 4, AnyOrder = Less | Equal | Greater };

/* Bounds.range owns the interval operations. As in native codegen,
 * an aggregate argument is passed by address, a binding by writable
 * address. The graph, its path links and its arena stay with the typer. */
void combineBounds(FloatBounds *result, const FloatBounds *other, long alternatives);
long restrictBounds(FloatBounds *result, const FloatBounds *other, long mask, long side, const FloatDomain *domain);
long compareBounds(const FloatBounds *left, const FloatBounds *right, long relation, long test);
long arithmeticBounds(FloatBounds *result, const FloatBounds *left, const FloatBounds *right,
                      long relation, unsigned char op, const FloatDomain *domain);

static int floatWidth(RangeNode *type)
{
    if (!type || type->kind != RangeNodeSpecialization || !type->resolvedDeclaration
        || !floatDeclaration(type->resolvedDeclaration)) return 0;
    RangeNode *width = scalarGeneric(type,"bits");
    if (!width || width->kind != RangeNodeInteger) return 0;
    return width->integer == 32 || width->integer == 64 ? (int)width->integer : 0;
}

static void keepBounds(Typer *typer, RangeNode *node, FloatBounds bounds)
{
    RangeFacts *facts = finding(typer,node);
    facts->bounds = NULL;
    if (bounds.low > bounds.high || (bounds.low == -INFINITY && bounds.high == INFINITY)) return;
    facts->bounds = rangeArenaAllocate(typer->report->arena,sizeof(*facts->bounds));
    *facts->bounds = bounds;
}

static int comparisonOrder(RangeNode *key, RangeNode *test)
{
    if (!test || test->kind != RangeNodeBinary) return 0;
    RangeFacts *facts = found(key,test);
    if (facts->lowered || !facts->resolvedDeclaration || !(facts->resolvedDeclaration->flags & RangeFlagBuiltin)) return 0;
    RangeNode *type = found(key,test->a)->type;
    if (!floatWidth(type) || found(key,test->b)->type != type) return 0;
    return same(test->name,"<") ? Less : same(test->name,">") ? Greater
        : same(test->name,"<=") ? Less | Equal : same(test->name,">=") ? Greater | Equal : 0;
}

/* An outcome shares its enclosing path with the other returns there.
 * The true edge enters the action. Only a leaving action establishes
 * the false edge for the statements that follow it. */
typedef struct OutcomePath {
    struct OutcomePath *parent;
    RangeNode *subject, *other;
    int order; /* subject compared to other, when both reads are stable */
    FloatBounds bounds;
} OutcomePath;

static int stableRead(RangeNode *key, RangeNode *expr)
{
    return expr->kind == RangeNodeName && !found(key,expr)->lowered && narrowablePath(key,expr);
}

static FloatBounds possibleBounds(RangeNode *key, RangeNode *expr, OutcomePath *path)
{
    if (!expr) return unknownBounds;
    RangeFacts *facts = found(key,expr);
    int width = floatWidth(facts->type);
    if (!width || facts->promoted || facts->narrowed || facts->lowered) return unknownBounds;
    if (expr->kind == RangeNodeFloat) {
        long long raw;
        if (!floatLiteralBits(expr->name,width,&raw)) return unknownBounds;
        double value = floatValue(raw,width);
        return (FloatBounds){value,value};
    }
    if (expr->kind == RangeNodeBinary) return facts->bounds ? *facts->bounds : unknownBounds;
    if (expr->kind == RangeNodeUnary && same(expr->name,"-") && facts->resolvedDeclaration
        && (facts->resolvedDeclaration->flags & RangeFlagBuiltin)) {
        FloatBounds value = possibleBounds(key,expr->a,path);
        return (FloatBounds){-value.high,-value.low};
    }
    if (expr->kind == RangeNodeCall && expr->a) {
        RangeFacts *callee = found(key,expr->a);
        if (!callee->resolvedDeclaration || callee->resolvedDeclaration->kind != RangeNodeFunction) return unknownBounds;
        FloatBounds *bounds = found(callee->specialization,callee->resolvedDeclaration)->bounds;
        return bounds ? *bounds : unknownBounds;
    }
    // Repeated reads must denote the same value. Never carry a path
    // fact through a state, binding, derived read or another call.
    if (!stableRead(key,expr)) return unknownBounds;
    FloatBounds *known = found(key,facts->resolvedDeclaration)->bounds;
    FloatBounds value = known ? *known : unknownBounds;
    for (; path; path = path->parent) {
        if (!sameNarrowedPath(key,expr,path->subject)) continue;
        combineBounds(&value,&path->bounds,0);
    }
    return value.low <= value.high ? value : unknownBounds;
}

static void assumeEdge(Typer *typer, RangeNode *condition, int truth)
{
    int order = comparisonOrder(typer->key,condition);
    if (!order) return;
    if (!truth) order ^= AnyOrder;
    FloatDomain domain = {floatWidth(found(typer->key,condition->a)->type),INFINITY};
    for (int side = 0; side < 2; ++side) {
        RangeNode *subject = side ? condition->b : condition->a;
        if (!stableRead(typer->key,subject)) continue;
        RangeNode *peer = side ? condition->a : condition->b;
        FloatBounds other = possibleBounds(typer->key,peer,typer->path);
        OutcomePath *edge = rangeArenaAllocate(typer->report->arena,sizeof(*edge));
        *edge = (OutcomePath){.parent=typer->path,.subject=subject,.other=stableRead(typer->key,peer) ? peer : NULL};
        edge->order = (int)restrictBounds(&edge->bounds,&other,order,side,&domain);
        typer->path = edge;
    }
}

/* Bounds alone lose x < y when the intervals overlap. Preserve both
 * directions of such a guard, but only for the very same values. */
static int relativeOrder(Typer *typer, RangeNode *left, RangeNode *right)
{
    RangeNode *key = typer->key;
    if (!stableRead(key,left) || !stableRead(key,right)) return AnyOrder;
    if (sameNarrowedPath(key,left,right)) return Equal;
    int order = AnyOrder;
    for (OutcomePath *path = typer->path; path; path = path->parent)
        if (path->other && sameNarrowedPath(key,left,path->subject) && sameNarrowedPath(key,right,path->other))
            order &= path->order;
    return order ? order : AnyOrder;
}

static void analyzeBinary(Typer *typer, RangeNode *expr)
{
    RangeFacts *facts = finding(typer,expr);
    facts->comparison = facts->safeArithmetic = 0;
    facts->bounds = NULL;
    if (facts->lowered || !facts->resolvedDeclaration || !(facts->resolvedDeclaration->flags & RangeFlagBuiltin)) return;
    RangeNode *type = found(typer->key,expr->a)->type;
    int width = floatWidth(type);
    if (!width || found(typer->key,expr->b)->type != type) return;
    FloatBounds a = possibleBounds(typer->key,expr->a,typer->path);
    FloatBounds b = possibleBounds(typer->key,expr->b,typer->path);
    int relation = relativeOrder(typer,expr->a,expr->b);
    int mask = comparisonOrder(typer->key,expr);
    if (mask) {
        facts->comparison = compareBounds(&a,&b,relation,mask);
        return;
    }
    const char *op = expr->name;
    if (facts->type != type || !(same(op,"+") || same(op,"-") || same(op,"*") || same(op,"/"))) return;
    FloatBounds result = unknownBounds;
    FloatDomain domain = {width,INFINITY};
    facts->safeArithmetic = arithmeticBounds(&result,&a,&b,relation,*op,&domain);
    keepBounds(typer,expr,result);
}

/* A switch node: a branch, a block given as a value (RangeFlagValue), or a
 * lowering, of a for loop or of a read through a macro type's face, which
 * has subjects. A value's type is the one its branches yield, each typed
 * with `expected` (or, without one, with the first value's type) as
 * context, as any value is. A branch that does not yield is a block that
 * must leave. */
static RangeNode *typeSwitch(Typer *typer, SourceScope *scope, RangeNode *node, RangeNode *expected, RangeNode *context, RangeNode *output)
{
    size_t errors = typer->report->errors;
    RangeArena *arena = typer->report->arena;
    size_t width = node->c ? node->c->itemCount : 1;
    RangeNode **types = rangeArenaAllocate(arena,(width ? width : 1) * sizeof(*types));
    int typed = 1;
    for (size_t k = 0; k < width; ++k) {
        types[k] = typeOf(typer,scope,node->c ? node->c->items[k] : node->a,NULL,context);
        typed &= types[k] != NULL;
    }
    int value = (node->flags & RangeFlagValue) != 0;
    RangeNode *type = NULL;
    for (size_t i = 0; i < node->itemCount; ++i) {
        RangeNode *entry = node->items[i];
        size_t narrowed = typer->narrowedCount; /* what the branch's condition narrows holds in its body */
        for (size_t j = 0; j < entry->itemCount; ++j) {
            // Reading checked where the row binds; its condition sees its bindings.
            RangeNode *row = entry->items[j], *bindings = row->c;
            typeRow(typer,scope,row,types,width,context);
            if (row->b) {
                SourceScope bound = {.owner=bindings ? bindings : entry,.parent=scope};
                expectType(typer,row->b,typer->booleanType,typeOf(typer,&bound,row->b,typer->booleanType,context),"condition");
            }
        }
        SourceScope body = {.owner=entry->c ? entry->c : entry,.parent=scope};
        if (entry->a) {
            RangeNode *actual = typeOf(typer,&body,entry->a,expected ? expected : type,context);
            RangeNode *callee = entry->a->kind == RangeNodeCall && entry->a->a ? found(typer->key,entry->a->a)->resolvedDeclaration : NULL;
            // A call of a function without a result yields nothing; one that
            // never returns diverges, so its branch yields no value.
            if (!actual && callee && callee->kind == RangeNodeFunction && !callee->b)
                typeError(typer,entry->a,"a branch of a block given as a value yields a value or diverges; '%s' returns no value",callee->name);
            if (!diverges(typer->key,entry->a)) type = armsType(typer,node,type,entry->a,actual);
            typer->narrowedCount = narrowed;
            continue;
        }
        OutcomePath *parent = typer->path;
        if (!width && entry->itemCount == 1) assumeEdge(typer,entry->items[0]->b,1);
        typeBlock(typer,&body,entry->b,context,output);
        typer->path = parent;
        typer->narrowedCount = narrowed;
        if (value && !exits(typer,typer->key,entry->b,typer->loops > 0))
            typeError(typer,entry->b,"a branch of a block given as a value yields a value or diverges; this block ends without return, break, continue, or a call that never returns");
    }
    if (value && !type && typer->report->errors == errors)
        typeError(typer,node,"no branch of this block given as a value yields a value");
    finding(typer,node)->type = type;
    // The lowerings with subjects match every value by how they are written.
    if (typed && typer->report->errors == errors && !width) typeConditionCoverage(typer,node);
    return type;
}

/* What a condition proves about stable values when it holds (`truth` 1)
 * or fails (0), pushed as narrowings. Holding: a case test narrows as it
 * does inside its arm, and `a & b` proves both. Failing: `a | b` proves
 * that neither holds, `!x` and `x != y` that `x` and `x = y` hold, and a
 * test of an optional for its case without a payload, `found = .absent`,
 * that it is present. Nothing else is proved; a negated test binds
 * nothing, so nothing that binds is pushed. */
static void narrowWhen(Typer *typer, RangeNode *condition, int truth)
{
    if (!condition) return;
    RangeFacts *facts = found(typer->key,condition);
    if (facts->lowered && (facts->lowered->kind == RangeNodeCaseTest || facts->lowered->kind == RangeNodeUnary)) {
        narrowWhen(typer,facts->lowered,truth);
        return;
    }
    if (condition->kind == RangeNodeUnary && same(condition->name,"!")) { narrowWhen(typer,condition->a,!truth); return; }
    if (condition->kind == RangeNodeBinary && same(condition->name,truth ? "&" : "|")) {
        narrowWhen(typer,condition->a,truth);
        narrowWhen(typer,condition->b,truth);
        return;
    }
    if (condition->kind != RangeNodeCaseTest) return;
    RangeNode *subject = condition->a, *pattern = condition->b, *type = found(typer->key,subject)->type;
    if (!type || !pattern || (pattern->flags & RangeFlagApplication) || !narrowablePath(typer->key,subject)) return;
    RangeNode *present = NULL, *payload = optionalWrapped(typer,type,&present), *tested = found(typer->key,pattern)->resolvedDeclaration;
    if (macroUnion(type)) {
        if (!truth || !tested || tested->kind != RangeNodeEnumCase || !tested->itemCount) return;
        pushNarrowed(typer,subject,tested,memberTypeIn(typer,type,tested->items[0]));
        return;
    }
    if (!payload || !tested) return;
    if (truth ? tested == present : tested != present) pushNarrowed(typer,subject,present,payload);
}

/* A block's statements in order. A branch whose action leaves (returns,
 * breaks, continues, or never returns) narrows the statements after it in
 * this block: they run only when its condition did not hold. */
static void typeBlock(Typer *typer, SourceScope *parent, RangeNode *block, RangeNode *context, RangeNode *output)
{
    if (!block) return;
    SourceScope scope = {.owner=block,.parent=parent};
    size_t mark = typer->narrowedCount;
    OutcomePath *parentPath = typer->path;
    size_t start = 0;
    size_t errors = typer->report->errors;
    // Check the final run too, even when it has no fallback.
    for (size_t i = 0; i <= block->itemCount; ++i) {
        RangeNode *node = i < block->itemCount ? block->items[i] : NULL;
        if (node) typeStatement(typer,&scope,node,context,output);
        if (node && node->kind == RangeNodeLet && floatWidth(found(typer->key,node)->type))
            keepBounds(typer,node,possibleBounds(typer->key,declarationValue(typer->key,node),typer->path));
        if (leavingBranch(typer,typer->key,node,typer->loops > 0)) {
            assumeEdge(typer,node->items[0]->items[0]->b,0);
            narrowWhen(typer,node->items[0]->items[0]->b,0);
            continue;
        }
        // An action that carries on ends the run: it may change the subject.
        RangeNode *fallback = node && node->kind == RangeNodeReturn ? node : NULL;
        if (typer->report->errors == errors && i > start && (i - start > 1 || fallback)) {
            RangeNode run = leavingRun(typer->report->arena,block,start,i,fallback);
            typeConditionCoverage(typer,&run);
        }
        start = i + 1;
    }
    typer->path = parentPath;
    typer->narrowedCount = mark;
}

static int genericBody(const RangeNode *);
static int checkOnce(Typer *, RangeNode *);

/* T?: the enum applying @optional, specialized with `type`. */
static RangeNode *optionalOf(Typer *typer, RangeNode *type, RangeNode *at)
{
    RangeNode *optional = NULL;
    size_t count = 0;
    RangeNodes applying = rangeGraphApplying(typer->report->units,typer->report->count,builtinName(BuiltinOptional));
    for (size_t i = 0; i < applying.count; ++i) {
        RangeNode *candidate = applying.items[i];
        if (candidate->kind == RangeNodeEnum && appliesBuiltin(candidate,BuiltinOptional)) { optional = candidate; ++count; }
    }
    if (count != 1 || !optional->generics || optional->generics->itemCount != 1
        || optional->generics->items[0]->kind != RangeNodeTypeParameter) return NULL;
    RangeNode **values = genericValues(typer->report->arena,optional);
    values[0] = type;
    int created = 0;
    RangeNode *specialization = internSpecialization(typer,optional,values,NULL,at,&created);
    if (created) queueLaws(typer,specialization,NULL,at);
    return specialization;
}

static const char *returnPlace(const RangeNode *at)
{
    static char place[2][320];
    static int which;
    which = !which;
    snprintf(place[which],sizeof(place[which]),"%s:%d:%d",at->path,at->line,at->column);
    return place[which];
}

/* A kept return's value, typed where it was written: in its scope, with
 * the narrowings there. */
static RangeNode *typeKept(Typer *typer, size_t i, RangeNode *expected, RangeNode *context)
{
    size_t mark = typer->narrowedCount, floor = typer->narrowedFloor;
    typer->narrowedFloor = mark;
    RangeNode **kept = typer->returns[i].narrowings;
    for (size_t j = 0; j < typer->returns[i].narrowingCount; ++j) pushNarrowed(typer,kept[3 * j],kept[3 * j + 1],kept[3 * j + 2]);
    RangeNode *type = typeOf(typer,typer->returns[i].scope,typer->returns[i].at->a,expected,context);
    typer->narrowedCount = mark;
    typer->narrowedFloor = floor;
    return typer->returns[i].type = type;
}

/* What a body's returns give, from the returns typing it first noted from
 * `base` on: the one type they give, T? where an absence or a T? stands
 * beside T, or none when no return gives a value and no path ends; without
 * returns, a body whose every path ends in a call that never returns gives
 * that call's type. A literal takes the type the others give, or its own
 * default when they give none; a `.case` takes the others' enum, or their
 * optional's case; a return that reads the function's own result takes what
 * the others give. Returns 0 when the returns give no one type. */
static int decideResult(Typer *typer, RangeNode *function, RangeNode *body, size_t base, RangeNode **result, RangeNode **giver,
                        RangeNode *context, int provisional)
{
    RangeNode *type = NULL, *from = NULL;
    int values = 0, dependent = 0, deferred = 0;
    for (size_t i = base; i < typer->returnCount; ++i) {
        values += typer->returns[i].form != ReturnBare;
        dependent += typer->returns[i].form == ReturnDependent;
    }
    for (int form = ReturnTyped; form <= ReturnLiteral && !type; ++form)
        for (size_t i = base; i < typer->returnCount; ++i) {
            if (typer->returns[i].form != form) continue;
            RangeNode *actual = form == ReturnLiteral ? typeKept(typer,i,NULL,context) : typer->returns[i].type, *at = typer->returns[i].at;
            if (!actual || actual == type) continue;
            if (deferredType(typer,actual)) { deferred = 1; continue; }
            if (!type) { type = actual; from = at; continue; }
            if (optionalWrapped(typer,type,NULL) == actual) continue;
            if (optionalWrapped(typer,actual,NULL) == type) { type = actual; from = at; continue; }
            RangeNode *both = holdingBoth(typer,type,actual,at);
            if (both && macroUnion(both)) { if (both != type) { type = both; from = at; } continue; }
            char first[160], second[160];
            describeType(first,sizeof(first),type); describeType(second,sizeof(second),actual);
            typeError(typer,at,"'%s' returns %s at %s and %s at %s; the returns of a function give one type",
                      function->name,first,returnPlace(from),second,returnPlace(at));
            return 0;
        }
    for (size_t i = base; i < typer->returnCount; ++i) {
        if (typer->returns[i].form != ReturnCase) continue;
        RangeNode *value = typer->returns[i].at->a, *named = value->kind == RangeNodeCall ? value->a : value;
        if (!type) {
            typeError(typer,typer->returns[i].at,"return .%s has no type to take its case from: no other return of '%s' gives one; "
                      "write its type with it, as in Light.red, or Int?.absent for an absence",named->name,function->name);
            return 0;
        }
        if (deferredType(typer,type)) continue;
        RangeNode *enumeration = isEnum(type) ? caseContext(typer,type,named->name) : NULL;
        if (enumeration && enumCase(enumeration->resolvedDeclaration,named->name)) continue;
        RangeNode *optional = optionalWrapped(typer,type,NULL) ? NULL : optionalOf(typer,type,value);
        if (optional && enumCase(optional->resolvedDeclaration,named->name)) type = optional;
    }
    if (!type && deferred) type = typer->deferred;
    if (!type && dependent && dependent == values && !provisional) {
        typeError(typer,function,"'%s' has no result to take: each of its returns reads what '%s' itself returns",
                  function->name,function->name);
        return 0;
    }
    *result = type ? type : typer->returnCount == base ? outcomeFlow(typer,typer->key,body,0).never : NULL;
    *giver = from;
    return 1;
}

/* The returns of a body typed once, in the result their types decided: a
 * literal and a `.case` are typed in it where they were written, and each
 * value becomes the result, promoted when the result is its optional. */
static void settleReturns(Typer *typer, RangeNode *function, size_t base, RangeNode *output, RangeNode *giver, RangeNode *context)
{
    FloatBounds bounds = {INFINITY,-INFINITY};
    for (size_t i = base; i < typer->returnCount; ++i) {
        RangeNode *at = typer->returns[i].at, *value = at->a, *actual = typer->returns[i].type;
        if (!value) {
            if (output && !unitType(typer,output)) { char t[160]; describeType(t,sizeof(t),output); typeError(typer,at,"return requires %s",t); }
            continue;
        }
        if (!output) continue;
        if (typer->returns[i].form == ReturnLiteral && actual != output) {
            actual = typeKept(typer,i,output,context);
            // A literal of another family, as "none" beside an Int, gives its own type.
            if (actual && actual != output && giver && !converts(output,actual) && !wrappingCase(typer,output,actual)) {
                char first[160], second[160];
                describeType(first,sizeof(first),output); describeType(second,sizeof(second),actual);
                typeError(typer,at,"'%s' returns %s at %s and %s at %s; the returns of a function give one type",
                          function->name,first,returnPlace(giver),second,returnPlace(at));
                continue;
            }
        } else if (typer->returns[i].form == ReturnCase) actual = typeKept(typer,i,output,context);
        coerce(typer,value,output,actual,"return");
        if (floatWidth(output) && !uninhabited(actual)) {
            FloatBounds given = possibleBounds(typer->key,value,typer->returns[i].path);
            combineBounds(&bounds,&given,1);
        }
    }
    if (floatWidth(output)) keepBounds(typer,function,bounds);
}

/* What a call of `function` typed under `key` gives. While the function's
 * returns are still deciding its result, a call of it reads none, in its own
 * body or in another function's reached from there, and the returns that
 * read it decide nothing; a function decided while it was is provisional,
 * and a call of that one reads what its other returns gave. */
static RangeNode *decidedResult(Typer *typer, RangeNode *function, RangeNode *key, RangeNode *at)
{
    (void)at;
    RangeFacts *facts = found(key,function);
    if (facts->found & RangeFlagResulting) {
        typer->pending = 1;
        for (size_t depth = 0; depth < typer->decidingCount; ++depth)
            if (typer->deciding[depth].function == function && typer->deciding[depth].key == key && depth < typer->reads)
                typer->reads = depth;
        return NULL;
    }
    for (size_t i = 0; i < typer->provisionalCount; ++i)
        if (typer->provisional[i].function == function && typer->provisional[i].key == key) {
            typer->pending = 1;
            if (typer->provisional[i].reads < typer->reads) typer->reads = typer->provisional[i].reads;
        }
    return facts->type;
}

/* A function decided at `depth` settles the provisional ones that read it,
 * or a function deciding inside it: when it is decided itself, they are
 * typed again where they are next called, as its body is typed again, and
 * when it is provisional too, they wait for what it waits for. Returns
 * whether any was settled. */
static int settleProvisional(Typer *typer, size_t depth, int decided, size_t reads)
{
    int settled = 0;
    size_t kept = 0;
    for (size_t i = 0; i < typer->provisionalCount; ++i) {
        if (typer->provisional[i].reads < depth) { typer->provisional[kept++] = typer->provisional[i]; continue; }
        if (!decided) { typer->provisional[i].reads = reads; typer->provisional[kept++] = typer->provisional[i]; continue; }
        RangeNode *key = typer->key;
        typer->key = typer->provisional[i].key;
        finding(typer,typer->provisional[i].function)->found &= ~(RangeFlagTyped | RangeFlagInvalid);
        typer->key = key;
        settled = 1;
    }
    typer->provisionalCount = kept;
    return settled;
}

/* What a call of `function` on `receiver` gives: the result type C or a
 * library declares, or what its body's returns give. */
static RangeNode *callResult(Typer *typer, SourceScope *scope, RangeNode *function, RangeNode *receiver, RangeNode *at)
{
    RangeNode *output = function->b;
    if (output) return resolveTypeReference(typer,scope,output->name,output->generics,output->flags,receiver,output);
    // A face holds what a constraint's macro emits without bodies: a function
    // with one gives what each type's own returns give, so a body checked
    // once against the face reads a result known only per specialization.
    if (!(function->flags & (RangeFlagBuiltin | RangeFlagExtern)) && function->owner && (function->owner->found & RangeFlagFace))
        return typer->deferred;
    if (!function->a) return NULL;
    return decidedResult(typer,function,typeOnDemand(typer,function,receiver),at);
}

static void typeFunction(Typer *typer, SourceScope *parent, RangeNode *function, RangeNode *context)
{
    if (found(typer->key,function)->found & RangeFlagTyped) return;
    finding(typer,function)->found |= RangeFlagTyped;
    // A generic body is typed for a use only once its check against its
    // constraints passed.
    RangeNode *body = function->a;
    if (body && typer->key && !(typer->key->found & RangeFlagOnce) && genericBody(function) && !checkOnce(typer,function)) {
        finding(typer,function)->found |= RangeFlagInvalid;
        body = NULL;
    }
    SourceScope scope = {.owner=function,.parent=parent};
    // An operator takes its right operand, or nothing when it is prefix.
    if (function->typeName && operatorName(function->name)) {
        int prefix = same(function->name,"-") || same(function->name,"!");
        int binary = !same(function->name,"!");
        if (!((binary && function->itemCount == 1) || (prefix && function->itemCount == 0)))
            typeError(typer,function,"operator '%s' takes %s; %s.%s takes %zu",function->name,
                      prefix && binary ? "one parameter, the right operand, or none as a prefix" : prefix ? "no parameters" : "one parameter, the right operand",
                      function->typeName,function->name,function->itemCount);
    }
    // `&` and `|` are the condition type's short-circuit logic, and they join
    // the case tests of a branch's condition: no other type declares them.
    if (function->typeName && (same(function->name,"&") || same(function->name,"|"))
        && (!(function->flags & RangeFlagBuiltin) || !context || context->resolvedDeclaration != typer->boolean))
        typeError(typer,function,"'%s' is reserved for Bool logic; %s cannot declare it",
                  function->name,function->typeName);
    // A method's receiver is specialized by the receiver's own parameters.
    if (function->typeName && context) finding(typer,methodReceiver(typer->report,function))->type = context;
    TyperContext outer = typerSave(typer);
    typer->narrowedFloor = typer->narrowedCount;
    typer->loops = 0;
    typer->inferring = 0;
    typer->closures = 0;
    typer->closureSite = NULL;
    typer->macro = NULL; /* a function a macro instantiates is not macro code */
    typer->arguments = 0;
    typer->function = function;
    typer->deriving = NULL;
    typer->path = NULL;
    for (size_t i = 0; i < function->itemCount; ++i)
        finding(typer,function->items[i])->type = declaredType(typer,&scope,function->items[i],context);
    // A result type is written only where C or a library implements the
    // function. A body gives what its returns give: it is typed once to find
    // that, while a call of the function in it reads no result, and then
    // again in the result, as any body is typed in its function's result.
    RangeNode *output = function->b
        ? resolveTypeReference(typer,&scope,function->b->name,function->b->generics,function->b->flags,context,function->b) : NULL;
    int gives = function->b || body;
    RangeNode *whole = body;
    if (body && !function->b) {
        size_t base = typer->returnCount;
        int pending = typer->pending;
        size_t reads = typer->reads;
        typer->pending = 0;
        finding(typer,function)->found |= RangeFlagResulting;
        size_t depth = typer->decidingCount;
        if (typer->decidingCount == typer->decidingCapacity) {
            typer->decidingCapacity = typer->decidingCapacity ? typer->decidingCapacity * 2 : 16;
            void *grown = rangeArenaAllocate(typer->report->arena,typer->decidingCapacity * sizeof(*typer->deciding));
            if (depth) memcpy(grown,typer->deciding,depth * sizeof(*typer->deciding));
            typer->deciding = grown;
        }
        typer->deciding[typer->decidingCount].function = function;
        typer->deciding[typer->decidingCount++].key = typer->key;
        typer->reads = depth + 1;
        typer->inferring = 2;
        typeBlock(typer,&scope,body,context,NULL);
        typer->inferring = 0;
        // A body that read a function deciding outside it is provisional:
        // its other returns decide, or nothing does yet.
        int provisional = typer->reads < depth;
        RangeNode *giver = NULL;
        int decided = decideResult(typer,function,body,base,&output,&giver,context,provisional);
        typer->decidingCount = depth;
        finding(typer,function)->found &= ~RangeFlagResulting;
        finding(typer,function)->type = output;
        typer->output = output;
        if (provisional) {
            if (typer->provisionalCount == typer->provisionalCapacity) {
                typer->provisionalCapacity = typer->provisionalCapacity ? typer->provisionalCapacity * 2 : 16;
                void *grown = rangeArenaAllocate(typer->report->arena,typer->provisionalCapacity * sizeof(*typer->provisional));
                if (typer->provisionalCount) memcpy(grown,typer->provisional,typer->provisionalCount * sizeof(*typer->provisional));
                typer->provisional = grown;
            }
            (void)settleProvisional(typer,depth,0,typer->reads);
            typer->provisional[typer->provisionalCount].function = function;
            typer->provisional[typer->provisionalCount].key = typer->key;
            typer->provisional[typer->provisionalCount++].reads = typer->reads;
        } else {
            // A body that read its own result, or a function that read it,
            // is typed again, in the result now known; in any other, only
            // the returns are, where they need it.
            if (settleProvisional(typer,depth,decided,0)) typer->pending = 1;
            if (!decided) finding(typer,function)->found |= RangeFlagInvalid;
            else if (typer->pending) typeBlock(typer,&scope,body,context,output);
            else settleReturns(typer,function,base,output,giver,context);
        }
        typer->returnCount = base;
        typer->pending = pending;
        typer->reads = reads;
        body = NULL;
    }
    finding(typer,function)->type = output;
    typer->output = output;
    if (body) typeBlock(typer,&scope,body,context,output);
    // A construct that returns a value returns one on every path.
    if (whole && output && !unitType(typer,output) && !uninhabited(output) && !deferredType(typer,output)
        && !(found(typer->key,function)->found & RangeFlagInvalid) && !exits(typer,typer->key,whole,0)) {
        char name[160], missing[512] = "";
        describeType(name,sizeof(name),output);
        size_t start = whole->itemCount;
        while (start && leavingBranch(typer,typer->key,whole->items[start - 1],0)) --start;
        if (start < whole->itemCount) (void)coveredRun(typer,whole,start,0,missing,sizeof(missing));
        if (*missing) typeError(typer,function,"'%s' returns %s, and returns nothing for %s",function->name,name,missing);
        else typeError(typer,function,"'%s' returns %s, and its end can be reached without returning",function->name,name);
    }
    // `a = b` is a condition, so a type's own `=` gives the condition type.
    if (function->typeName && same(function->name,"=") && typer->booleanType && output != typer->booleanType && !deferredType(typer,output)
        && gives && !(found(typer->key,function)->found & RangeFlagInvalid)) {
        char name[160] = "no value", condition[160];
        if (output) describeType(name,sizeof(name),output);
        describeType(condition,sizeof(condition),typer->booleanType);
        typeError(typer,function,"%s's '=' must return %s; it returns %s",function->typeName,condition,name);
    }
    typerRestore(typer,outer);
}

/* A macro's body is typed as a function's is, returning no value, in place
 * and once, as it is first applied: its parameters, its locals, and
 * top-level functions are in scope; `#target` is the declaration it is
 * attached to, a value of its target type; #graph code is typed where it lands, its splices here. Typing at
 * the first application reports what the source pass would then, and a body
 * with anything unresolved or mistyped does not run. A macro never applied
 * is typed after macro time; the source pass checked it. */
static void typeMacro(Typer *typer, SourceScope *parent, RangeNode *macro, int diagnose)
{
    if (!macro->a || (macro->found & RangeFlagTyped)) return; /* a @builtin macro has no body */
    size_t errors = typer->report->errors;
    if (diagnose) diagnoseSourceNode(typer->report,parent,macro,0);
    macro->found |= RangeFlagTyped;
    SourceScope scope = {.owner=macro,.parent=parent};
    TyperContext outer = typerSave(typer);
    typer->narrowedFloor = typer->narrowedCount;
    typer->function = NULL;
    typer->output = NULL;
    typer->macro = macro;
    typer->key = NULL; /* a macro's body is typed once, in place */
    for (size_t i = 0; i < macro->itemCount; ++i) finding(typer,macro->items[i])->type = declaredType(typer,&scope,macro->items[i],NULL);
    typeBlock(typer,&scope,macro->a,NULL,NULL);
    checkMutations(typer,macro->a);
    typerRestore(typer,outer);
    if (typer->report->errors != errors) macro->found |= RangeFlagInvalid;
}

/* Two written types are the same when they are spelled alike: name, flags,
 * and generic arguments. Used where types are not resolved: generic templates. */
static int sameTypeSyntax(const RangeNode *x, const RangeNode *y)
{
    if (!x || !y) return x == y;
    if (x->kind != y->kind || !same(x->name ? x->name : "",y->name ? y->name : "") || x->integer != y->integer
        || x->flags != y->flags || x->itemCount != y->itemCount) return 0;
    if (!sameTypeSyntax(x->a,y->a) || !sameTypeSyntax(x->generics,y->generics)) return 0;
    for (size_t i = 0; i < x->itemCount; ++i) if (!sameTypeSyntax(x->items[i],y->items[i])) return 0;
    return 1;
}

/* Overloads differ in their labels or parameter types. Two functions of one
 * scope with the same name, labels, and parameter types are ambiguous: no
 * call could choose between them. */
static void checkOverloads(Typer *typer, RangeNode *owner)
{
    for (size_t i = 0; i < owner->itemCount; ++i) {
        RangeNode *second = owner->items[i];
        if (second->kind != RangeNodeFunction) continue;
        for (size_t j = 0; j < i; ++j) {
            RangeNode *first = owner->items[j];
            if (first->kind != RangeNodeFunction || !same(first->name,second->name) || first->itemCount != second->itemCount) continue;
            int differ = 0;
            for (size_t k = 0; k < first->itemCount && !differ; ++k) {
                RangeNode *x = first->items[k], *y = second->items[k];
                if (!sameInputLabel(x,y)) differ = 1;
                else if (found(typer->key,x)->type && found(typer->key,y)->type) differ = found(typer->key,x)->type != found(typer->key,y)->type;
                else differ = (x->flags & ~RangeFlagBinding) != (y->flags & ~RangeFlagBinding) || !sameTypeSyntax(x->b,y->b);
            }
            if (differ) continue;
            char origin[512];
            if (first->emittedBy) snprintf(origin,sizeof(origin),"first emitted by @%s at %s:%d",first->emittedBy->name,first->emittedBy->path,first->emittedBy->line);
            else snprintf(origin,sizeof(origin),"first declared at %s:%d",first->path,first->line);
            RangeNode *at = second->emittedBy ? second->emittedBy : second;
            sourceDiagnostic(typer->report,at,0,"type","ambiguous: %s is declared twice with the same signature; %s",second->name,origin);
            break;
        }
    }
}

static void typeConstruct(Typer *, SourceScope *, RangeNode *);
static void typeLaws(Typer *, RangeNode *, RangeNode *);

/* A case's payload fields are typed in the enum's own specialization; its
 * methods see that specialization as `self`. A generic enum's are typed per
 * specialization the program uses, as they are used. */
static void typeEnum(Typer *typer, SourceScope *parent, RangeNode *declaration)
{
    RangeNode *context = ownSpecialization(typer,declaration);
    SourceScope scope = {.owner=declaration,.parent=parent};
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *item = declaration->items[i];
        if (item->kind == RangeNodeEnumCase && context)
            for (size_t j = 0; j < item->itemCount; ++j) typeMember(typer,&scope,item->items[j],context);
        else if (item->kind == RangeNodeConstruct) typeConstruct(typer,&scope,item);
        else if (item->kind == RangeNodeEnum) typeEnum(typer,&scope,item);
    }
    // Methods are typed once every case's payload is; a generic one per specialization.
    for (size_t i = 0; context && i < declaration->itemCount; ++i)
        if (declaration->items[i]->kind == RangeNodeFunction && !genericTemplate(declaration->items[i]))
            typeFunction(typer,&scope,declaration->items[i],context);
    typeLaws(typer,declaration,context ? context : onceSpecialization(typer,declaration));
    checkOverloads(typer,declaration);
    checkBodiesOnce(typer,declaration);
}

/* The first member of `declaration`, at `index` or later, that a member
 * default refers to by bare name: defaults run in declaration order, so they
 * see only the members before them. */
static RangeNode *laterMember(RangeNode *key, RangeNode *declaration, size_t index, RangeNode *node, unsigned depth)
{
    if (!node || depth > 64 || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct || node->kind == RangeNodeEnum) return NULL;
    RangeNode *target = node->kind == RangeNodeName ? found(key,node)->resolvedDeclaration : NULL;
    for (size_t i = index; target && i < declaration->itemCount; ++i)
        if (declaration->items[i] == target) return target;
    // A derived member before it is computed from its own expression, read now.
    if (target && target->kind == RangeNodeDerived && memberOf(declaration,target)) {
        RangeNode *value = declarationValue(key,target);
        RangeNode *later = value == target ? NULL : laterMember(key,declaration,index,value,depth + 1);
        for (size_t i = 0; !later && value == target && i < target->itemCount; ++i)
            later = laterMember(key,declaration,index,target->items[i],depth + 1);
        if (later) return later;
    }
    RangeNode *later = laterMember(key,declaration,index,node->a,depth);
    if (!later) later = laterMember(key,declaration,index,node->b,depth);
    for (size_t i = 0; !later && i < node->itemCount; ++i) later = laterMember(key,declaration,index,node->items[i],depth);
    return later;
}

/* `let height: width` and `let area: width * 2` are defaults computed at
 * construction from the members declared before them, supplied or defaulted.
 * Unlike `derived`, they are evaluated once. */
static void checkMemberDefaults(Typer *typer, RangeNode *declaration)
{
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *member = declaration->items[i];
        if (!constructionInput(member)) continue;
        RangeNode *later = NULL;
        if (member->typeName && !(member->flags & RangeFlagApplication)) {
            // A bare name: a member copied, or a type required.
            RangeNode *named = !member->generics && !(member->flags & RangeFlagOptional) ? findMember(declaration,member->typeName) : NULL;
            for (size_t j = i; named && j < declaration->itemCount; ++j) if (declaration->items[j] == named) later = named;
            if (!later && named && named->kind == RangeNodeDerived && member->rhsReference)
                later = laterMember(typer->key,declaration,i,member->rhsReference,0);
        } else if (member->typeName) {
            for (size_t j = 0; !later && j < member->itemCount; ++j) later = laterMember(typer->key,declaration,i,member->items[j],0);
        } else later = laterMember(typer->key,declaration,i,rangeNodeRHS(member),0);
        if (later == member)
            typeError(typer,member,"the default of '%s' refers to '%s' itself",member->name,member->name);
        else if (later)
            typeError(typer,member,"the default of '%s' refers to '%s', which is declared after it; a default sees only the members before it",
                      member->name,later->name);
    }
}

/* Whether a member's type is written as one of its declaration's generics,
 * which a use may fill with a type that has no values. */
static int namesGeneric(const RangeNode *declaration, const RangeNode *member)
{
    for (size_t i = 0; member->typeName && !member->generics && declaration->generics && i < declaration->generics->itemCount; ++i)
        if (same(declaration->generics->items[i]->name,member->typeName)) return 1;
    return 0;
}

/* The C laws on a construct's or enum's members and functions, in `view`,
 * one of its specializations, under its key, with every member and payload
 * field typed there: its own as typing in order reaches it, any other once
 * typing is done. Without a view, only what holds for every specialization. */
static void typeLaws(Typer *typer, RangeNode *declaration, RangeNode *view)
{
    TyperContext outer = typerTop(typer);
    typer->key = keyOf(declaration,view);
    for (size_t i = 0; view && i < declaration->itemCount; ++i) {
        RangeNode *item = declaration->items[i];
        if (rangeNodeDeclaresValue(item->kind)) {
            RangeNode *type = memberTypeIn(typer,view,item);
            if (declaration->kind == RangeNodeConstruct && constructionInput(item) && uninhabited(type) && !namesGeneric(declaration,item)) {
                char name[160]; describeType(name,sizeof(name),type);
                typeError(typer,item,"'%s' has type %s, which has no values, so %s could never be constructed",
                          item->name,name,declaration->name);
            }
        }
        for (size_t j = 0; item->kind == RangeNodeEnumCase && j < item->itemCount; ++j) (void)memberTypeIn(typer,view,item->items[j]);
    }
    if (view) checkMemberDefaults(typer,declaration);
    checkIteration(typer,declaration,view);
    checkInsertion(typer,declaration,view);
    typerRestore(typer,outer);
}

static void typeMemberIn(Typer *typer, SourceScope *scope, RangeNode *item, RangeNode *context)
{
    // A binding names the type of the state it is given; it has no value of its own.
    if (item->kind == RangeNodeBinding) {
        if (item->typeName && !(item->flags & RangeFlagApplication) && !item->a && !item->itemCount) {
            finding(typer,item)->type = declaredType(typer,scope,item,context);
            if (!declarationValue(typer->key,item)) return;
        }
        typeError(typer,item,"binding '%s' has no initial value; it is given a state at construction, written $ before the state's name",item->name);
        return;
    }
    if (item->typeName && (item->flags & RangeFlagApplication)) {
        // A member initialized by construction, e.g. `state from: Point(x: 0)`.
        if (!lookupFunction(typer->report,scope,item->typeName) && !importedFunction(typer->report,item->path,item->typeName))
            finding(typer,item)->type = typeConstruction(typer,scope,item,item->typeName,item->generics,item->flags,
                                          item->items,item->itemCount,context);
        else if (item->kind == RangeNodeDerived) finding(typer,item)->type = typeInitializerCall(typer,scope,item,context); /* computed on each read */
        else typeError(typer,item,"member '%s' cannot be initialized by calling '%s'",item->name,item->typeName);
        return;
    }
    finding(typer,item)->type = declaredType(typer,scope,item,context);
    // A derived member is computed from its expression on every read; it is never supplied.
    if (item->kind == RangeNodeDerived && !declarationValue(typer->key,item))
        typeError(typer,item,"derived '%s' needs the expression it is computed from",item->name);
}

/* A construct's members and methods are typed in its own specialization,
 * in order; a generic construct's are checked once and typed per
 * specialization the program uses, as they are used. */
static void typeConstruct(Typer *typer, SourceScope *parent, RangeNode *declaration)
{
    RangeNode *context = ownSpecialization(typer,declaration);
    SourceScope scope = {.owner=declaration,.parent=parent};
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *item = declaration->items[i];
        if (rangeNodeDeclaresValue(item->kind) && context) typeMember(typer,&scope,item,context);
        else if (item->kind == RangeNodeFunction && !genericTemplate(item) && context) typeFunction(typer,&scope,item,context);
        else if (item->kind == RangeNodeConstruct) typeConstruct(typer,&scope,item);
        else if (item->kind == RangeNodeEnum) typeEnum(typer,&scope,item);
    }
    typeLaws(typer,declaration,context ? context : onceSpecialization(typer,declaration));
    checkOverloads(typer,declaration);
    checkBodiesOnce(typer,declaration);
}

/* ---- layout --------------------------------------------------------------
 * A scalar (see scalarDeclaration) is exactly `bits` wide, signed as `signed`
 * says, both generics as its specialization holds them; a float has no
 * `signed`. Its members are its meaning, not separate storage. Any other construct lays its members out in
 * order with natural alignment. A @many member is an 8-byte address. C reads
 * widths from the specialization it materialized; it never names a construct. */

/* A scalar's generic `name` (bits or signed) as a specialization holds it. */
RangeNode *scalarGeneric(const RangeNode *specialization, const char *name)
{
    RangeNode *declared = specialization->resolvedDeclaration->generics;
    for (size_t i = 0; declared && i < declared->itemCount; ++i)
        if (declared->items[i]->kind != RangeNodeTypeParameter && same(declared->items[i]->name,name))
            return specialization->values ? specialization->values[i] : rangeNodeRHS(declared->items[i]);
    return NULL;
}

/* A scalar's generic `signed`, a case of the condition type: its tag is the
 * truth. -1 when it holds anything else. */
int scalarSigned(Typer *typer, const RangeNode *specialization)
{
    RangeNode *signedness = scalarGeneric(specialization,"signed");
    RangeNode *entry = signedness && signedness->kind == RangeNodeCase ? enumCase(typer->boolean,signedness->name) : NULL;
    return entry ? entry->integer != 0 : -1;
}

/* Grammar constructs describe C's graph nodes: C provides their values at
 * compile time, and they have no runtime layout. */
static int graphConstruct(Typer *typer, const RangeNode *declaration)
{
    RangeNode *shapes = typer->report->arena->graphTypes;
    for (size_t i = 0; shapes && i < shapes->itemCount; ++i)
        if (shapes->items[i]->resolvedDeclaration == declaration) return 1;
    return 0;
}

/* A wide, acyclic value can reach many more types than its nesting depth.
 * Keep the common case on the stack without treating a full list as a cycle. */
typedef struct {
    RangeNode *local[64], **seen;
    size_t count, capacity;
} Containment;

static int firstVisit(Containment *visit, RangeNode *type)
{
    if (!visit->seen) {
        visit->seen = visit->local;
        visit->capacity = sizeof(visit->local)/sizeof(*visit->local);
    }
    for (size_t i = 0; i < visit->count; ++i) if (visit->seen[i] == type) return 0;
    if (visit->count == visit->capacity) {
        visit->capacity *= 2;
        RangeNode **more = malloc(visit->capacity * sizeof(*more));
        if (!more) abort();
        memcpy(more,visit->seen,visit->count * sizeof(*more));
        if (visit->seen != visit->local) free(visit->seen);
        visit->seen = more;
    }
    visit->seen[visit->count++] = type;
    return 1;
}

/* Whether a value of `type` holds a value of `target` in its own bytes,
 * through construct members and enum payloads stored inline. */
static int containsInline(Typer *typer, RangeNode *type, RangeNode *target, Containment *visit)
{
    if (type == target) return 1;
    if (!type || type->kind != RangeNodeSpecialization || type->scalarBits) return 0;
    RangeNode *declaration = type->resolvedDeclaration;
    if (graphConstruct(typer,declaration)) return 0;
    if (!firstVisit(visit,type)) return 0;
    size_t field = 0;
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *item = declaration->items[i];
        if (declaration->kind == RangeNodeEnum) {
            if (item->kind != RangeNodeEnumCase) continue;
            for (size_t j = 0; j < item->itemCount; ++j, ++field) {
                if (type->layout == 2 && type->memberBoxed && type->memberBoxed[field]) continue;
                if (containsInline(typer,memberTypeIn(typer,type,item->items[j]),target,visit)) return 1;
            }
        } else if (rangeNodeDeclaresValue(item->kind) && item->kind != RangeNodeDerived && !builtinMember(item) && !(item->flags & RangeFlagMany)
                   && containsInline(typer,memberTypeIn(typer,type,item),target,visit)) return 1;
    }
    return 0;
}

/* A union: a tag, then the largest case's payload inline. A field whose type
 * contains the union itself, directly or through constructs and other enums,
 * is stored out of line in a reference-counted block like @many storage, with
 * one slot. A union without payloads is a scalar: just its tag. */
static int layoutVariant(Typer *typer, RangeNode *specialization, RangeNode *at)
{
    RangeNode *declaration = specialization->resolvedDeclaration;
    size_t cases = 0, fields = 0;
    for (size_t i = 0; i < declaration->itemCount; ++i)
        if (declaration->items[i]->kind == RangeNodeEnumCase) { ++cases; fields += declaration->items[i]->itemCount; }
    size_t tag = cases <= 256 ? 1 : cases <= 65536 ? 2 : 4;
    specialization->variantTag = (int)tag;
    if (!fields) {
        int bits = 1;
        while (bits < 32 && ((size_t)1 << bits) < cases) ++bits;
        specialization->scalarBits = bits;
        specialization->scalarSigned = 0;
        specialization->size = specialization->alignment = tag;
        specialization->layout = 2;
        return 1;
    }
    RangeArena *arena = typer->report->arena;
    specialization->memberOffsets = rangeArenaAllocate(arena,fields * sizeof(size_t));
    specialization->memberTypes = rangeArenaAllocate(arena,fields * sizeof(RangeNode *));
    specialization->memberBoxed = rangeArenaAllocate(arena,fields);
    size_t *sizes = rangeArenaAllocate(arena,fields * sizeof(size_t)), payloadAlignment = 1;
    int known = 1;
    for (size_t i = 0, k = 0; i < declaration->itemCount; ++i) {
        RangeNode *entry = declaration->items[i];
        if (entry->kind != RangeNodeEnumCase) continue;
        for (size_t j = 0; j < entry->itemCount; ++j, ++k) {
            RangeNode *type = memberTypeIn(typer,specialization,entry->items[j]);
            specialization->memberTypes[k] = type;
            specialization->memberOffsets[k] = SIZE_MAX;
            Containment visit = {.count=0};
            specialization->memberBoxed[k] = type && type->kind == RangeNodeSpecialization
                && containsInline(typer,type,specialization,&visit);
            if (visit.seen != visit.local) free(visit.seen);
            size_t alignment;
            if (specialization->memberBoxed[k]) { sizes[k] = 8; alignment = 8; }
            else if (!type || type->kind != RangeNodeSpecialization || !layoutOf(typer,type,entry->items[j])) {
                known = 0;
                specialization->integer = 1; /* the cause lies in a field's type, reported there */
                continue;
            } else { sizes[k] = type->size; alignment = type->alignment; }
            if (alignment > payloadAlignment) payloadAlignment = alignment;
        }
    }
    if (!known) { specialization->layout = 2; specialization->size = specialization->alignment = 0; return 0; }
    size_t start = (tag + payloadAlignment - 1) / payloadAlignment * payloadAlignment, end = start;
    for (size_t i = 0, k = 0; i < declaration->itemCount; ++i) {
        RangeNode *entry = declaration->items[i];
        if (entry->kind != RangeNodeEnumCase) continue;
        size_t offset = start;
        for (size_t j = 0; j < entry->itemCount; ++j, ++k) {
            size_t alignment = specialization->memberBoxed[k] ? 8 : specialization->memberTypes[k]->alignment;
            offset = (offset + alignment - 1) / alignment * alignment;
            specialization->memberOffsets[k] = offset;
            offset += sizes[k];
        }
        if (offset > end) end = offset;
    }
    size_t alignment = payloadAlignment > tag ? payloadAlignment : tag;
    specialization->alignment = alignment;
    specialization->size = (end + alignment - 1) / alignment * alignment;
    specialization->layout = 2;
    (void)at;
    return 1;
}

/* ---- kept derived members ------------------------------------------------
 * A derived member whose expression calls a function keeps its result in
 * the value, beside a mark: the result is computed again only when a state
 * it reads has been written since. One made of operators, member reads and
 * constructions is computed where it is read, which costs less than the
 * mark. A derived member is not kept when a write to what it reads could
 * happen where the graph does not follow it: it reads a binding, @many
 * storage, a member holding a binding, or a state given with $ to a binding
 * member. Which are kept is decided once every body is typed. */
typedef struct { RangeNode *key, *owner; unsigned char *read; int calls, depth; } Reads;

static void derivedReads(Reads *reads, RangeNode *node)
{
    if (!node || reads->depth > 64) return;
    RangeFacts *facts = found(reads->key,node);
    RangeNode *declaration = facts->resolvedDeclaration;
    if (node->kind == RangeNodeName && declaration) {
        size_t index = 0;
        while (index < reads->owner->itemCount && reads->owner->items[index] != declaration) ++index;
        if (declaration->kind == RangeNodeFunction && declaration->typeName) {
            // A sibling method reads any member of the receiver.
            for (size_t i = 0; i < reads->owner->itemCount; ++i)
                if (rangeNodeDeclaresValue(reads->owner->items[i]->kind) && reads->owner->items[i]->kind != RangeNodeDerived) reads->read[i] = 1;
        } else if (index < reads->owner->itemCount && !reads->read[index]) {
            reads->read[index] = 1;
            if (declaration->kind == RangeNodeDerived) {
                // What a sibling derived member reads, this one reads.
                RangeNode *value = declarationValue(reads->key,declaration);
                ++reads->depth;
                if (value != declaration) derivedReads(reads,value);
                else for (size_t i = 0; i < declaration->itemCount; ++i) derivedReads(reads,declaration->items[i]);
                --reads->depth;
            }
        }
    }
    if (node->kind == RangeNodeCall && node->a && !reads->depth) {
        RangeNode *callee = found(reads->key,node->a)->resolvedDeclaration;
        reads->calls |= callee && (callee->kind == RangeNodeFunction || callee->kind == RangeNodeParameter);
    }
    derivedReads(reads,node->a); derivedReads(reads,node->b); derivedReads(reads,node->c);
    derivedReads(reads,facts->lowered);
    for (size_t i = 0; i < node->itemCount; ++i) derivedReads(reads,node->items[i]);
}

/* Whether laying `type` out now would meet a layout still being computed. */
static int layoutBusy(Typer *typer, RangeNode *type, Containment *visit)
{
    if (!type || type->kind != RangeNodeSpecialization || type->layout == 1) return 1;
    if (type->layout == 2) return 0;
    RangeNode *declaration = type->resolvedDeclaration;
    if (graphConstruct(typer,declaration) || declaration->kind == RangeNodeMacro) return 0;
    if (!firstVisit(visit,type)) return 0;
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *item = declaration->items[i];
        if (declaration->kind == RangeNodeEnum) {
            for (size_t j = 0; item->kind == RangeNodeEnumCase && j < item->itemCount; ++j)
                if (layoutBusy(typer,memberTypeIn(typer,type,item->items[j]),visit)) return 1;
        } else if (rangeNodeDeclaresValue(item->kind) && item->kind != RangeNodeDerived && item->kind != RangeNodeBinding
                   && !builtinMember(item) && !(item->flags & RangeFlagMany) && layoutBusy(typer,memberTypeIn(typer,type,item),visit)) return 1;
    }
    return 0;
}

/* A member's type in a specialization of its construct, once. */
static void typeMember(Typer *typer, SourceScope *scope, RangeNode *item, RangeNode *context)
{
    if (found(typer->key,item)->found & RangeFlagTyped) return;
    finding(typer,item)->found |= RangeFlagTyped;
    // A derived member is computed on the instance it is read on, an instance of its owner.
    if (item->kind == RangeNodeDerived && scope && scope->owner && scope->owner->kind == RangeNodeConstruct) item->owner = scope->owner;
    RangeNode *outer = typer->deriving;
    typer->deriving = item->kind == RangeNodeDerived && item->owner && item->owner->kind == RangeNodeConstruct ? item : NULL;
    typeMemberIn(typer,scope,item,context);
    typer->deriving = outer;
}

/* Whether the derived member at `index` keeps its result in `specialization`. */
static int keeps(Typer *typer, RangeNode *specialization, size_t index)
{
    RangeNode *declaration = specialization->resolvedDeclaration, *derived = declaration->items[index];
    RangeNode *key = keyOf(declaration,specialization);
    if (!typer->keeping || !(found(key,derived)->found & RangeFlagTyped)) return 0;
    RangeNode *type = found(key,derived)->type;
    Containment visit = {.count=0};
    if (!type || type->kind != RangeNodeSpecialization || macroTimeType(typer,type) || abstractType(type) || holdsBinding(typer,type)) return 0;
    int busy = layoutBusy(typer,type,&visit);
    if (visit.seen != visit.local) free(visit.seen);
    if (busy) return 0;
    size_t count = declaration->itemCount;
    Reads reads = {.key=key,.owner=declaration,.read=rangeArenaAllocate(typer->report->arena,count ? count : 1)};
    memset(reads.read,0,count);
    RangeNode *value = declarationValue(key,derived);
    if (value != derived) derivedReads(&reads,value);
    else for (size_t i = 0; i < derived->itemCount; ++i) derivedReads(&reads,derived->items[i]);
    int kept = reads.calls;
    for (size_t i = 0; kept && i < count; ++i) {
        RangeNode *member = declaration->items[i];
        if (!reads.read[i]) continue;
        if (member->kind == RangeNodeDerived) { if (holdsBinding(typer,found(key,member)->type)) kept = 0; continue; }
        if (member->kind == RangeNodeBinding || (member->flags & RangeFlagMany) || (member->found & RangeFlagHeld)) kept = 0;
        else if ((member->kind == RangeNodeLet || member->kind == RangeNodeState) && !builtinMember(member)
                 && holdsBinding(typer,memberTypeIn(typer,specialization,member))) kept = 0;
    }
    if (kept && !layoutOf(typer,type,derived)) kept = 0;
    if (kept) {
        if (!specialization->memberFeeds) {
            specialization->memberFeeds = rangeArenaAllocate(typer->report->arena,count * count);
            memset(specialization->memberFeeds,0,count * count);
        }
        for (size_t i = 0; i < count; ++i) {
            if (!reads.read[i]) continue;
            specialization->memberFeeds[index * count + i] = 1;
            declaration->items[i]->found |= RangeFlagFeeds;
        }
    }
    return kept;
}

int layoutOf(Typer *typer, RangeNode *specialization, RangeNode *at)
{
    if (!specialization || specialization->kind != RangeNodeSpecialization) return 0;
    if (specialization->layout == 2) return specialization->size || specialization->alignment;
    RangeNode *declaration = specialization->resolvedDeclaration;
    char name[160];
    if (specialization->layout == 1) {
        describeType(name,sizeof(name),specialization);
        sourceDiagnostic(typer->report,at,0,"layout","%s has no layout: it contains itself",name);
        return 0;
    }
    // A grammar kind's values and a macro type's are declarations, which
    // exist only up to macro time.
    if (graphConstruct(typer,declaration) || declaration->kind == RangeNodeMacro) {
        specialization->layout = 2;
        specialization->integer = 1; /* graph value: runtime uses report it */
        return 0;
    }
    specialization->layout = 1;
    if (declaration->kind == RangeNodeEnum) return layoutVariant(typer,specialization,at);
    size_t size = 0, alignment = 1;
    int known = 1;
    if (bytesDeclaration(declaration)) {
        // UTF-8 bytes held by C: an address, a byte count, and the block that
        // owns them, or zero for a literal's bytes in the executable. Its
        // other members are its meaning, not separate storage.
        size = 24;
        alignment = 8;
    } else if (scalarDeclaration(declaration)) {
        RangeNode *width = scalarGeneric(specialization,"bits");
        int isFloat = floatDeclaration(declaration);
        int isSigned = isFloat ? 0 : scalarSigned(typer,specialization);
        long long bits = width && width->kind == RangeNodeInteger ? width->integer : 0;
        if (!width || width->kind != RangeNodeInteger)
            sourceDiagnostic(typer->report,declaration,0,"layout","%s is a scalar, so its generic 'bits' must be an integer bit width",declaration->name);
        if (isSigned < 0)
            sourceDiagnostic(typer->report,declaration,0,"layout","%s is a scalar, so its generic 'signed' must be a boolean",declaration->name);
        if (isFloat && bits != 32 && bits != 64) bits = 0; /* its law reports any other width */
        specialization->scalarBits = bits > 0 && bits <= 64 ? (int)bits : 0;
        specialization->scalarSigned = isSigned > 0;
        specialization->scalarFloat = isFloat;
        if (bits <= 0 || bits > 64) {
            if (bits > 64) sourceDiagnostic(typer->report,declaration,0,"layout","scalars wider than 64 bits are not implemented");
            known = 0;
        } else {
            size = (size_t)((bits + 7) / 8);
            alignment = size <= 1 ? 1 : size <= 2 ? 2 : size <= 4 ? 4 : 8;
            size = alignment; /* a scalar occupies its aligned width */
        }
    } else {
        RangeArena *arena = typer->report->arena;
        size_t items = declaration->itemCount ? declaration->itemCount : 1;
        specialization->memberOffsets = rangeArenaAllocate(arena,items * sizeof(size_t));
        specialization->memberTypes = rangeArenaAllocate(arena,items * sizeof(RangeNode *));
        for (size_t i = 0; i < declaration->itemCount; ++i) {
            specialization->memberOffsets[i] = SIZE_MAX;
            specialization->memberTypes[i] = NULL;
        }
        for (size_t i = 0; i < declaration->itemCount; ++i) {
            RangeNode *member = declaration->items[i];
            // A derived member is computed where it is read: it takes storage only for a result it keeps.
            if (!rangeNodeDeclaresValue(member->kind) || builtinMember(member)) continue;
            if (member->kind == RangeNodeDerived && !keeps(typer,specialization,i)) continue;
            size_t memberSize, memberAlignment;
            RangeNode *type = NULL;
            // @many storage holds its block's address; a binding, its owner's cell's.
            if ((member->flags & RangeFlagMany) || member->kind == RangeNodeBinding) { memberSize = 8; memberAlignment = 8; }
            else {
                type = memberTypeIn(typer,specialization,member);
                if (!type || type->kind != RangeNodeSpecialization || !layoutOf(typer,type,member)) {
                    known = 0;
                    specialization->integer = 1; /* the cause lies in a member's type, reported there */
                    continue;
                }
                memberSize = type->size; memberAlignment = type->alignment;
            }
            if (member->kind == RangeNodeDerived) ++memberSize; /* its mark, after the result: 1 while the result is current */
            size = (size + memberAlignment - 1) / memberAlignment * memberAlignment;
            specialization->memberOffsets[i] = size;
            specialization->memberTypes[i] = type;
            size += memberSize;
            if (memberAlignment > alignment) alignment = memberAlignment;
        }
        size = (size + alignment - 1) / alignment * alignment;
    }
    specialization->layout = 2;
    if (!known) { specialization->size = 0; specialization->alignment = 0; return 0; }
    specialization->size = size;
    specialization->alignment = alignment;
    return 1;
}

/* ---- mutation -------------------------------------------------------------
 * A method changes its receiver when it assigns one of its construct's members,
 * calls a sibling that does, or calls the slot builtins resize and write. Such a
 * method may only be called on a state value: `state` is what permits change. */

static RangeNode *ownerOf(Typer *typer, const RangeNode *function)
{
    if (!function->typeName) return NULL;
    RangeNode *owner = sourceLookup(typer->report,NULL,function->typeName,2);
    return owner && owner->kind == RangeNodeConstruct ? owner : NULL;
}

static int memberOf(const RangeNode *owner, const RangeNode *node)
{
    for (size_t i = 0; owner && node && i < owner->itemCount; ++i) if (owner->items[i] == node) return 1;
    return 0;
}

/* What a function does, answered by its body and by what the functions it
 * calls do: whether it changes its receiver, say. Of functions that call each
 * other in a circle each says no until one says yes; then the noes are asked
 * again. The answer is kept in the bits `known` and `yes` of the function. */
typedef struct Question {
    int known, unsure; /* unsure: a no was read that may change yet */
    struct { RangeNode *function, *key; } *asked; size_t count, capacity;
} Question;

static int answer(Typer *typer, RangeNode *function, RangeNode *key, int known, int yes, int (*body)(Typer *, RangeNode *))
{
    Question *outer = typer->question, own = {.known=known}, *question = outer && outer->known == known ? outer : &own;
    int kept = found(key,function)->found, result;
    if (kept & known) {
        if (!(kept & yes)) question->unsure = 1;
        return (kept & yes) != 0;
    }
    if (typer->early && function->a && !(kept & RangeFlagTyped)) { typer->early = 2; return 1; }
    RangeNode *within = typer->key;
    typer->key = key;
    typer->question = question;
    for (int again = 1; again;) {
        if (question->count == question->capacity) {
            question->capacity = question->capacity * 2 + 16;
            question->asked = realloc(question->asked,question->capacity * sizeof(*question->asked));
            if (!question->asked) abort();
        }
        question->asked[question->count].function = function;
        question->asked[question->count++].key = key;
        finding(typer,function)->found |= known;
        result = body(typer,function);
        if (result) finding(typer,function)->found |= yes;
        if (question != &own) break;
        int said = 0;
        for (size_t i = 0; i < own.count; ++i) said |= found(own.asked[i].key,own.asked[i].function)->found & yes;
        again = own.unsure && said && !result && typer->early != 2;
        int forgotten = typer->early == 2 ? known | yes : own.unsure && said ? known : 0;
        for (size_t i = 0; i < own.count; ++i) {
            RangeFacts *facts = found(own.asked[i].key,own.asked[i].function);
            if (typer->early == 2 || !(facts->found & yes)) facts->found &= ~forgotten;
        }
        own.count = 0;
        own.unsure = 0;
    }
    free(own.asked);
    typer->question = outer;
    typer->key = within;
    return result;
}

static int mutates(Typer *, RangeNode *, RangeNode *);
static int derivedBinds(Typer *, RangeNode *, RangeNode *, unsigned);

static int mutatesIn(Typer *typer, RangeNode *owner, RangeNode *node)
{
    if (!node) return 0;
    if (node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return 0;
    // Writing the receiver's state, passing it to a binding, or calling on
    // it a method that changes its own receiver, changes the receiver;
    // writing through a binding changes the binding's owner.
    RangeNode *written = node->kind == RangeNodeAssign || node->kind == RangeNodeBindingArgument ? node->a : NULL;
    if (node->kind == RangeNodeCall && node->a && node->a->kind == RangeNodeMemberAccess) {
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *callee = call->resolvedDeclaration;
        if (callee && callee->kind == RangeNodeFunction && mutates(typer,callee,call->specialization)) written = node->a->a;
    }
    if (node->kind == RangeNodeMemberAccess) {
        // `row.body`, where body binds row's state, binds the receiver's when row is its member.
        RangeNode *member = found(typer->key,node)->resolvedDeclaration, *type = found(typer->key,node->a)->type;
        if (member && member->kind == RangeNodeDerived && type && type->kind == RangeNodeSpecialization
            && derivedBinds(typer,member,keyOf(type->resolvedDeclaration,type),0)) written = node->a;
    }
    if (written) {
        RangeNode *root = written;
        int through = 0;
        for (; root && root->kind == RangeNodeMemberAccess; root = root->a) {
            RangeNode *step = found(typer->key,root)->resolvedDeclaration;
            through |= step && step->kind == RangeNodeBinding;
        }
        RangeNode *declaration = root && root->kind == RangeNodeName ? found(typer->key,root)->resolvedDeclaration : NULL;
        through |= bindingInput(declaration);
        if (!through && memberOf(owner,declaration)) return 1;
    }
    if (node->kind == RangeNodeCall && node->a && node->a->kind == RangeNodeName) {
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *callee = call->resolvedDeclaration;
        if (callee && callee->kind == RangeNodeFunction && memberOf(owner,callee) && mutates(typer,callee,call->specialization)) return 1;
    }
    if (node->kind == RangeNodeName) {
        // Reading a derived member that binds the receiver's state binds it here too.
        RangeNode *declaration = found(typer->key,node)->resolvedDeclaration;
        if (declaration && declaration->kind == RangeNodeDerived && memberOf(owner,declaration) && derivedBinds(typer,declaration,typer->key,0)) return 1;
    }
    if (mutatesIn(typer,owner,node->a) || mutatesIn(typer,owner,node->b) || mutatesIn(typer,owner,node->c)
        || mutatesIn(typer,owner,found(typer->key,node)->lowered)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (mutatesIn(typer,owner,node->items[i])) return 1;
    return 0;
}

static int mutatesBody(Typer *typer, RangeNode *function) { return mutatesIn(typer,ownerOf(typer,function),function->a); }

/* Whether `function`, as typed under `key`, changes its receiver. */
static int mutates(Typer *typer, RangeNode *function, RangeNode *key)
{
    if (function->flags & RangeFlagBuiltin) return builtinTrait(function,BuiltinMutates);
    return answer(typer,function,key,RangeFlagMutationKnown,RangeFlagMutating,mutatesBody);
}

/* The collection a list of values is built in: it lives only while the
 * expression is computed, so adding to it changes nothing outside. */
static int ownCollection(const RangeNode *node)
{
    return node && node->kind == RangeNodeState && (node->flags & RangeFlagImplicit);
}

/* Whether `node` is `within` or written inside it. */
static int inside(const RangeNode *within, const RangeNode *node)
{
    if (!within || !node) return 0;
    if (within == node || ownCollection(node)) return 1;
    if (inside(within->a,node) || inside(within->b,node) || inside(within->c,node) || inside(within->rhsReference,node)) return 1;
    for (size_t i = 0; i < within->itemCount; ++i) if (inside(within->items[i],node)) return 1;
    return 0;
}

/* Whether `node`, in a function's body, writes the state its binding
 * parameter was passed: it assigns the parameter or a member path of it,
 * calls on it a method that changes its receiver, or passes it on with $. */
static int writesBinding(Typer *typer, RangeNode *parameter, RangeNode *node)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return 0;
    RangeNode *root = NULL;
    if (node->kind == RangeNodeAssign || node->kind == RangeNodeBindingArgument) root = node->a;
    else if (node->kind == RangeNodeCall && node->a && node->a->kind == RangeNodeMemberAccess) {
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *function = call->resolvedDeclaration;
        if (function && function->kind == RangeNodeFunction && mutates(typer,function,call->specialization)) root = node->a->a;
    }
    while (root && root->kind == RangeNodeMemberAccess) root = root->a;
    if (root && root->kind == RangeNodeName && found(typer->key,root)->resolvedDeclaration == parameter) return 1;
    if (writesBinding(typer,parameter,node->a) || writesBinding(typer,parameter,node->b) || writesBinding(typer,parameter,node->c)
        || writesBinding(typer,parameter,found(typer->key,node)->lowered)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (writesBinding(typer,parameter,node->items[i])) return 1;
    return 0;
}

/* ---- what a held binding binds ---------------------------------------------
 * A value holding a binding lives no longer than the states it binds. Every
 * body is typed when this is asked, so a value is followed to where its
 * bindings were made: `$place` names the state; a let leads to the value it
 * was given; a member read or a call leads to what it was read from or given.
 *
 *   returned   it binds only what outlives the call: the receiver's state, a
 *              binding, or what a parameter's value binds
 *   stored     into a local, it binds nothing declared deeper than that local;
 *              into the receiver, only what a parameter's value or the
 *              receiver's own values bind, never the receiver's own state,
 *              which a copy of the receiver would leave behind
 *   given      through a binding parameter, into the state the caller passed
 *              with $: only what a let parameter's value binds, which the
 *              caller checks against that state where it calls
 *   local      it binds only states declared inside one body, so a write
 *              through it changes nothing outside */
enum { RootsStored, RootsOwn, RootsGiven, RootsReturned, RootsLocal };

typedef struct {
    int mode;
    RangeNode *block; /* stored: where the holder is declared; local: the body */
    RangeNode *body;  /* the function or derived member the value is in */
    RangeNode *owner; /* the receiver's construct, or NULL */
    RangeNode *seen[32]; size_t count; unsigned depth;
} Roots;

static RangeNode *rooted(Typer *, Roots *, RangeNode *, int);
static RangeNode *storedInto(Typer *, Roots *, RangeNode *, RangeNode *);
static int derivedBinds(Typer *, RangeNode *, RangeNode *, unsigned);

/* The name a place starts at, and whether the path goes through a binding. */
static RangeNode *placeRoot(Typer *typer, RangeNode *place, int *through)
{
    RangeNode *root = place;
    for (; root && root->kind == RangeNodeMemberAccess; root = root->a) {
        RangeNode *step = found(typer->key,root)->resolvedDeclaration;
        if (through && step && step->kind == RangeNodeBinding) *through = 1;
    }
    RangeNode *declaration = root && root->kind == RangeNodeName ? found(typer->key,root)->resolvedDeclaration : NULL;
    if (through && bindingInput(declaration)) *through = 1;
    return declaration;
}

/* The value a case's `let` takes its payload from, under `node`: the subject
 * of the switch or case test that binds it. A loop variable is one. */
static RangeNode *boundFrom(Typer *typer, RangeNode *node, const RangeNode *declaration)
{
    if (!node) return NULL;
    if (node->kind == RangeNodeSwitch)
        for (size_t i = 0; i < node->itemCount; ++i) if (node->items[i]->c && memberOf(node->items[i]->c,declaration)) return node->a;
    if (node->kind == RangeNodeCaseTest && node->b && node->b->c && memberOf(node->b->c,declaration)) return node->a;
    RangeNode *from = boundFrom(typer,node->a,declaration);
    if (!from) from = boundFrom(typer,node->b,declaration);
    if (!from) from = boundFrom(typer,node->c,declaration);
    if (!from) from = boundFrom(typer,found(typer->key,node)->lowered,declaration);
    for (size_t i = 0; !from && i < node->itemCount; ++i) from = boundFrom(typer,node->items[i],declaration);
    return from;
}

/* The value a local was given, followed for what it binds. */
static RangeNode *rootedValue(Typer *typer, Roots *roots, RangeNode *at, RangeNode *declaration)
{
    for (size_t i = 0; i < roots->count; ++i) if (roots->seen[i] == declaration) return NULL;
    if (roots->count == sizeof(roots->seen)/sizeof(*roots->seen)) return at;
    roots->seen[roots->count++] = declaration;
    RangeNode *value = declarationValue(typer->key,declaration), *bad = NULL;
    if (!value) value = boundFrom(typer,roots->body,declaration);
    if (!value) return at;
    if (value != declaration) return rooted(typer,roots,value,0);
    for (size_t i = 0; !bad && i < declaration->itemCount; ++i) bad = rooted(typer,roots,declaration->items[i],0);
    return bad;
}

/* `declaration` is what a value was read from, or with `bound` the state a
 * `$` names or a member's own state is bound in. Gives `at` when the mode
 * does not allow it. */
static RangeNode *rootedIn(Typer *typer, Roots *roots, RangeNode *at, RangeNode *declaration, int bound)
{
    if (!rangeNodeDeclaresValue(declaration->kind) && declaration->kind != RangeNodeParameter && declaration->kind != RangeNodeBinding)
        return NULL;
    if (ownCollection(declaration)) return NULL; /* a list being built: its values are followed where they are written */
    int local = roots->mode == RootsLocal;
    int given = roots->mode == RootsGiven;
    if (bindingInput(declaration)) return roots->mode == RootsOwn || given || local ? at : NULL;
    if (declaration->kind == RangeNodeParameter) return local ? at : NULL;
    if (roots->owner && memberOf(roots->owner,declaration)) return local || given || (bound && roots->mode == RootsOwn) ? at : NULL;
    int let = declaration->kind == RangeNodeLet || declaration->kind == RangeNodeDerived;
    switch (roots->mode) {
    case RootsStored:
        if (memberOf(roots->block,declaration) || !inside(roots->block,declaration)) return NULL;
        return let && !bound ? rootedValue(typer,roots,at,declaration) : at;
    case RootsOwn: case RootsGiven:
        return let && !bound ? rootedValue(typer,roots,at,declaration) : at;
    case RootsReturned: {
        if (bound || (!let && declaration->kind != RangeNodeState)) return at;
        RangeNode *bad = rootedValue(typer,roots,at,declaration);
        if (!bad && !let) bad = storedInto(typer,roots,roots->body,declaration);
        return bad ? at : NULL;
    }
    default:
        if (!inside(roots->block,declaration)) return at;
        if (bound) return declaration->kind == RangeNodeState ? NULL : at;
        return let ? rootedValue(typer,roots,at,declaration) : at;
    }
}

/* The first part of `node` that binds what the mode does not allow, or NULL.
 * With `place`, node is read as the place whose own state is bound. */
static RangeNode *rooted(Typer *typer, Roots *roots, RangeNode *node, int place)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return NULL;
    if (roots->depth > 64) return node;
    RangeNode *bad = NULL, *type = found(typer->key,node)->type;
    roots->depth++;
    switch (node->kind) {
    case RangeNodeBindingArgument: {
        int through = 0;
        RangeNode *declaration = placeRoot(typer,node->a,&through);
        if (through) bad = roots->mode == RootsOwn || roots->mode == RootsGiven || roots->mode == RootsLocal ? node : NULL;
        else if (declaration) bad = rootedIn(typer,roots,node,declaration,1);
        break;
    }
    case RangeNodeName: {
        RangeNode *declaration = found(typer->key,node)->resolvedDeclaration;
        if (declaration && (place || holdsBinding(typer,type))) bad = rootedIn(typer,roots,node,declaration,place);
        break;
    }
    case RangeNodeMemberAccess:
        // A member that holds a binding where its owner holds none binds the owner's own state.
        if (place || holdsBinding(typer,type)) bad = rooted(typer,roots,node->a,place || !holdsBinding(typer,found(typer->key,node->a)->type));
        break;
    case RangeNodeList:
        for (size_t i = 0; !bad && i < node->itemCount; ++i) bad = rooted(typer,roots,node->items[i],0);
        break;
    case RangeNodeCall: {
        if (place) { bad = node; break; } /* what a call gives is not a place */
        if (type && !holdsBinding(typer,type)) break;
        RangeFacts *call = node->a ? found(typer->key,node->a) : NULL;
        RangeNode *callee = call ? call->resolvedDeclaration : NULL;
        if (callee && callee->kind == RangeNodeFunction && node->a->kind == RangeNodeMemberAccess) {
            RangeNode *receiver = node->a->a;
            if (holdsBinding(typer,found(typer->key,receiver)->type)) bad = rooted(typer,roots,receiver,0);
            else if (mutates(typer,callee,call->specialization)) bad = rooted(typer,roots,receiver,1);
        } else if (callee && callee->kind == RangeNodeFunction && callee->typeName && node->a->kind == RangeNodeName) {
            // A sibling method gives what the receiver holds, or binds the receiver's state.
            int binds = mutates(typer,callee,call->specialization);
            if (roots->mode == RootsLocal || roots->mode == RootsGiven || (roots->mode == RootsOwn && binds)) bad = node;
        }
        for (size_t i = 0; !bad && i < node->itemCount; ++i) bad = rooted(typer,roots,node->items[i],0);
        if (!bad) bad = rooted(typer,roots,found(typer->key,node)->lowered,0);
        break;
    }
    default:
        bad = rooted(typer,roots,node->a,0);
        if (!bad) bad = rooted(typer,roots,node->b,0);
        if (!bad) bad = rooted(typer,roots,node->c,0);
        if (!bad) bad = rooted(typer,roots,found(typer->key,node)->lowered,0);
        for (size_t i = 0; !bad && i < node->itemCount; ++i) bad = rooted(typer,roots,node->items[i],0);
        break;
    }
    roots->depth--;
    return bad;
}

/* What `node`, in a function's body, stores into the state local `holder`:
 * what it assigns it, and what it gives a call that may change it. */
static RangeNode *storedInto(Typer *typer, Roots *roots, RangeNode *node, RangeNode *holder)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return NULL;
    RangeNode *bad = NULL;
    if (node->kind == RangeNodeAssign && placeRoot(typer,node->a,NULL) == holder) bad = rooted(typer,roots,node->b,0);
    if (node->kind == RangeNodeCall && node->a) {
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *callee = call->resolvedDeclaration;
        int stores = callee && callee->kind == RangeNodeFunction && node->a->kind == RangeNodeMemberAccess
            && placeRoot(typer,node->a->a,NULL) == holder && mutates(typer,callee,call->specialization);
        for (size_t i = 0; !stores && i < node->itemCount; ++i) {
            RangeNode *passed = node->items[i] ? node->items[i]->a : NULL;
            stores = passed && passed->kind == RangeNodeBindingArgument && placeRoot(typer,passed->a,NULL) == holder;
        }
        for (size_t i = 0; stores && !bad && i < node->itemCount; ++i) {
            RangeNode *passed = node->items[i] ? node->items[i]->a : NULL;
            if (passed && passed->kind == RangeNodeBindingArgument && placeRoot(typer,passed->a,NULL) == holder) continue;
            bad = rooted(typer,roots,node->items[i],0);
        }
    }
    if (!bad) bad = storedInto(typer,roots,node->a,holder);
    if (!bad) bad = storedInto(typer,roots,node->b,holder);
    if (!bad) bad = storedInto(typer,roots,node->c,holder);
    if (!bad) bad = storedInto(typer,roots,found(typer->key,node)->lowered,holder);
    for (size_t i = 0; !bad && i < node->itemCount; ++i) bad = storedInto(typer,roots,node->items[i],holder);
    return bad;
}

/* The node `declaration` is declared in, under `node`. */
static RangeNode *declaredIn(RangeNode *node, const RangeNode *declaration)
{
    if (!node) return NULL;
    if (memberOf(node,declaration)) return node;
    RangeNode *in = declaredIn(node->a,declaration);
    if (!in) in = declaredIn(node->b,declaration);
    if (!in) in = declaredIn(node->c,declaration);
    for (size_t i = 0; !in && i < node->itemCount; ++i) in = declaredIn(node->items[i],declaration);
    return in;
}

static RangeNode *receiverOf(const RangeNode *within)
{
    return within && within->owner && within->owner->kind == RangeNodeConstruct ? within->owner : NULL;
}

/* A value holding a binding is stored in the place `target`, or with no
 * target in the receiver: `value` binds nothing that ends before the place. */
static void storedBinding(Typer *typer, RangeNode *at, RangeNode *target, RangeNode *value)
{
    Roots roots = {.mode=RootsOwn,.body=typer->within,.owner=receiverOf(typer->within)};
    int through = 0;
    RangeNode *declaration = target ? placeRoot(typer,target,&through) : NULL;
    if (target && !declaration) return; /* a value a call gave: what is stored in it goes no further */
    if (through) {
        // Through the function's own binding parameter the place is the caller's, who checks what
        // each let parameter's value binds against it. Through a binding member it is its owner's.
        int member = 0;
        for (RangeNode *step = target; step && step->kind == RangeNodeMemberAccess; step = step->a) {
            RangeNode *read = found(typer->key,step)->resolvedDeclaration;
            if (read && read->kind == RangeNodeBinding) member = 1;
        }
        roots.mode = RootsGiven;
        if (member || declaration->kind != RangeNodeParameter || rooted(typer,&roots,value,0)) bindingEscape(typer,at,value);
        return;
    }
    if (declaration && !(roots.owner && memberOf(roots.owner,declaration))) {
        roots.mode = RootsStored;
        roots.block = declaredIn(typer->within,declaration);
        if (!roots.block) roots.block = typer->within;
    }
    if (rooted(typer,&roots,value,0)) bindingEscape(typer,at,value);
}

/* ---- writes through a binding ---------------------------------------------
 * A function writes through a binding when it assigns one it was given or
 * holds, or gives a function that does a value binding more than its own
 * locals. Binding a state writes nothing. */

static int throughBinding(Typer *, RangeNode *, RangeNode *);

/* Whether the call `node` writes, through a binding, a state declared
 * outside `body`. */
static int callWritesThrough(Typer *typer, RangeNode *body, RangeNode *owner, RangeNode *node)
{
    RangeFacts *call = found(typer->key,node->a);
    RangeNode *callee = call->resolvedDeclaration;
    if (!callee || callee->kind != RangeNodeFunction) return 0;
    Roots roots = {.mode=RootsLocal,.block=body,.body=body,.owner=owner};
    if (mutates(typer,callee,call->specialization) && node->a->kind == RangeNodeMemberAccess) {
        // `list.append(…)` where list is a binding changes the state it names.
        int through = 0;
        (void)placeRoot(typer,node->a->a,&through);
        if (through) return 1;
    }
    RangeNode **inputs = rangeArenaAllocate(typer->report->arena,(node->itemCount ? node->itemCount : 1) * sizeof(*inputs));
    callInputs(callee,node,inputs);
    for (size_t i = 0; i < node->itemCount; ++i) {
        RangeNode *parameter = inputs[i], *passed = node->items[i] ? node->items[i]->a : NULL;
        if (!parameter || !(parameter->flags & RangeFlagBinding) || !passed || passed->kind != RangeNodeBindingArgument) continue;
        int through = 0;
        (void)placeRoot(typer,passed->a,&through);
        if (!through) continue;
        RangeNode *outer = typer->key;
        typer->key = call->specialization;
        int writes = writesBinding(typer,parameter,callee->a);
        typer->key = outer;
        if (writes) return 1;
    }
    if (!throughBinding(typer,callee,call->specialization)) return 0;
    if (node->a->kind == RangeNodeName && callee->typeName) return 1; /* a sibling writes through what the receiver holds */
    if (node->a->kind == RangeNodeMemberAccess && holdsBinding(typer,found(typer->key,node->a->a)->type)
        && rooted(typer,&roots,node->a->a,0)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) {
        RangeNode *passed = node->items[i] ? node->items[i]->a : NULL;
        if (!passed || (passed->kind != RangeNodeBindingArgument && !holdsBinding(typer,found(typer->key,passed)->type))) continue;
        roots.count = 0; roots.depth = 0;
        if (rooted(typer,&roots,passed,0)) return 1;
    }
    return 0;
}

static int throughBindingIn(Typer *typer, RangeNode *function, RangeNode *node)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return 0;
    if (node->kind == RangeNodeAssign) {
        int through = 0;
        (void)placeRoot(typer,node->a,&through);
        if (through) return 1;
    }
    if (node->kind == RangeNodeCall && node->a && callWritesThrough(typer,function->a,receiverOf(function),node)) return 1;
    if (throughBindingIn(typer,function,node->a) || throughBindingIn(typer,function,node->b) || throughBindingIn(typer,function,node->c)
        || throughBindingIn(typer,function,found(typer->key,node)->lowered)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (throughBindingIn(typer,function,node->items[i])) return 1;
    return 0;
}

static int throughBindingBody(Typer *typer, RangeNode *function) { return throughBindingIn(typer,function,function->a); }

/* Whether `function`, as typed under `key`, writes through a binding. */
static int throughBinding(Typer *typer, RangeNode *function, RangeNode *key)
{
    if (function->flags & RangeFlagBuiltin) return 0;
    return answer(typer,function,key,RangeFlagThroughKnown,RangeFlagThrough,throughBindingBody);
}

/* ---- writing the receiver --------------------------------------------------
 * A method that changes its receiver either writes it or only binds its
 * state with $. A derived value may call the second kind. */

static int writes(Typer *, RangeNode *, RangeNode *);

static int writesIn(Typer *typer, RangeNode *owner, RangeNode *node)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return 0;
    RangeNode *written = node->kind == RangeNodeAssign ? node->a : NULL;
    if (node->kind == RangeNodeCall && node->a) {
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *callee = call->resolvedDeclaration;
        if (callee && callee->kind == RangeNodeFunction) {
            if (node->a->kind == RangeNodeMemberAccess && writes(typer,callee,call->specialization)) written = node->a->a;
            if (node->a->kind == RangeNodeName && memberOf(owner,callee) && writes(typer,callee,call->specialization)) return 1;
            RangeNode **inputs = rangeArenaAllocate(typer->report->arena,(node->itemCount ? node->itemCount : 1) * sizeof(*inputs));
            callInputs(callee,node,inputs);
            for (size_t i = 0; i < node->itemCount; ++i) {
                RangeNode *parameter = inputs[i], *passed = node->items[i] ? node->items[i]->a : NULL;
                if (!parameter || !(parameter->flags & RangeFlagBinding) || !passed || passed->kind != RangeNodeBindingArgument) continue;
                int through = 0;
                RangeNode *declaration = placeRoot(typer,passed->a,&through);
                if (through || !memberOf(owner,declaration)) continue;
                RangeNode *outer = typer->key;
                typer->key = call->specialization;
                int wrote = writesBinding(typer,parameter,callee->a);
                typer->key = outer;
                if (wrote) return 1;
            }
        }
    }
    if (written) {
        int through = 0;
        RangeNode *declaration = placeRoot(typer,written,&through);
        if (!through && memberOf(owner,declaration)) return 1;
    }
    if (writesIn(typer,owner,node->a) || writesIn(typer,owner,node->b) || writesIn(typer,owner,node->c)
        || writesIn(typer,owner,found(typer->key,node)->lowered)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (writesIn(typer,owner,node->items[i])) return 1;
    return 0;
}

static int writesBody(Typer *typer, RangeNode *function) { return writesIn(typer,ownerOf(typer,function),function->a); }

/* Whether `function`, as typed under `key`, writes its receiver's state. */
static int writes(Typer *typer, RangeNode *function, RangeNode *key)
{
    if (function->flags & RangeFlagBuiltin) return mutates(typer,function,key);
    return answer(typer,function,key,RangeFlagWritingKnown,RangeFlagWriting,writesBody);
}

/* ---- using the receiver -----------------------------------------------------
 * A function uses the value it is called on when it names a member that holds
 * a value, its enum for its value, or calls on itself a function that does.
 * One that does not may be called through its type's name: Folder.home(). */

static int uses(Typer *, RangeNode *, RangeNode *);

/* What `node`, in the body of `function`, uses of the value it is called on:
 * a member, the receiver, or a sibling that uses one; or NULL. */
static RangeNode *usedIn(Typer *typer, RangeNode *function, RangeNode *node)
{
    if (!node) return NULL;
    RangeFacts *facts = found(typer->key,node);
    RangeNode *named = node->kind == RangeNodeName ? facts->resolvedDeclaration : NULL, *used = NULL;
    if (named && (named == function->receiver
                  || (memberOf(function->owner,named) && (rangeNodeDeclaresValue(named->kind) || named->kind == RangeNodeBinding)))) return named;
    if (named && named->kind == RangeNodeFunction && memberOf(function->owner,named) && uses(typer,named,facts->specialization)) return named;
    if (!used) used = usedIn(typer,function,node->a);
    if (!used) used = usedIn(typer,function,node->b);
    if (!used) used = usedIn(typer,function,node->c);
    if (!used) used = usedIn(typer,function,facts->lowered);
    if (!used) used = usedIn(typer,function,node->rhsReference); /* `let kept: path`, a copy */
    for (size_t i = 0; !used && i < node->itemCount; ++i) used = usedIn(typer,function,node->items[i]);
    return used;
}

static int usesBody(Typer *typer, RangeNode *function) { return usedIn(typer,function,function->a) != NULL; }

/* Whether `function`, as typed under `key`, uses the value it is called on. */
static int uses(Typer *typer, RangeNode *function, RangeNode *key)
{
    // A primitive works on what its type holds, if it holds anything.
    if (function->flags & RangeFlagBuiltin) {
        for (size_t i = 0; function->owner && i < function->owner->itemCount; ++i)
            if (rangeNodeDeclaresValue(function->owner->items[i]->kind)) return 1;
        return 0;
    }
    return answer(typer,function,key,RangeFlagUsingKnown,RangeFlagUsing,usesBody);
}

/* `Folder.size()`, where size uses path, is refused, and says so. */
static int checkCalledType(Typer *typer, RangeNode *call)
{
    RangeFacts *facts = found(typer->key,call->a);
    RangeNode *function = facts->resolvedDeclaration, *type = found(typer->key,call->a->a)->type;
    if (!function || function->kind != RangeNodeFunction || !type || abstractType(type) || !uses(typer,function,facts->specialization)) return 1;
    RangeNode *used = function, *key = facts->specialization, *outer = typer->key;
    for (int i = 0; used && used->kind == RangeNodeFunction && i < 64; ++i) {
        // A sibling is typed under the key of the function that calls it.
        typer->key = key;
        used = usedIn(typer,used,used->a);
    }
    typer->key = outer;
    const char *name = type->resolvedDeclaration->name;
    const char *article = strchr("AEIOU",name[0]) ? "an" : "a";
    if (used && used->kind != RangeNodeFunction)
        typeError(typer,call->a,"'%s' uses '%s', so it is called on %s %s, not on '%s' itself",function->name,used->name,article,name,name);
    else typeError(typer,call->a,"'%s' uses the value it is called on, so it is called on %s %s, not on '%s' itself",function->name,article,name,name);
    return 0;
}

/* Whether a derived member binds its receiver's state: its expression gives
 * one with $, reads a derived member that does, or calls a method that does.
 * Reading it then needs a receiver declared with state, as that method does. */
static int bindsIn(Typer *typer, RangeNode *owner, RangeNode *self, RangeNode *node, unsigned depth)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return 0;
    if (node->kind == RangeNodeBindingArgument) {
        int through = 0;
        RangeNode *declaration = placeRoot(typer,node->a,&through);
        if (!through && memberOf(owner,declaration)) return 1;
    }
    if (node->kind == RangeNodeName) {
        RangeNode *declaration = found(typer->key,node)->resolvedDeclaration;
        if (declaration && declaration != self && declaration->kind == RangeNodeDerived && memberOf(owner,declaration)
            && derivedBinds(typer,declaration,typer->key,depth + 1)) return 1;
    }
    if (node->kind == RangeNodeCall && node->a && node->a->kind == RangeNodeName) {
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *callee = call->resolvedDeclaration;
        if (callee && callee->kind == RangeNodeFunction && memberOf(owner,callee) && mutates(typer,callee,call->specialization)) return 1;
    }
    if (bindsIn(typer,owner,self,node->a,depth) || bindsIn(typer,owner,self,node->b,depth) || bindsIn(typer,owner,self,node->c,depth)
        || bindsIn(typer,owner,self,found(typer->key,node)->lowered,depth)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (bindsIn(typer,owner,self,node->items[i],depth)) return 1;
    return 0;
}

static int derivedBinds(Typer *typer, RangeNode *derived, RangeNode *key, unsigned depth)
{
    RangeNode *owner = receiverOf(derived);
    if (!owner || depth > 16 || !(found(key,derived)->found & RangeFlagTyped)) return 0;
    RangeNode *outer = typer->key;
    typer->key = key;
    RangeNode *value = declarationValue(key,derived);
    int result = value && value != derived ? bindsIn(typer,owner,derived,value,depth) : 0;
    for (size_t i = 0; value == derived && !result && i < derived->itemCount; ++i) result = bindsIn(typer,owner,derived,derived->items[i],depth);
    typer->key = outer;
    return result;
}

/* A derived value is computed from others and changes nothing: its
 * expression writes no value declared outside it, directly, by calling a
 * method that writes its receiver, by passing it with $ to a function that
 * writes it, or through a binding. Giving a state with $ to a binding member
 * binds it and writes nothing. The first such write is reported. */
static int derivedWrites(Typer *typer, RangeNode *derived, RangeNode *node)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return 0;
    if (node->kind == RangeNodeCall && node->a) {
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *function = call->resolvedDeclaration;
        RangeNode **inputs = function && function->kind == RangeNodeFunction
            ? rangeArenaAllocate(typer->report->arena,(node->itemCount ? node->itemCount : 1) * sizeof(*inputs)) : NULL;
        if (inputs) callInputs(function,node,inputs);
        for (size_t i = 0; inputs && i < node->itemCount; ++i) {
            RangeNode *parameter = inputs[i], *passed = node->items[i]->a;
            if (!parameter || !(parameter->flags & RangeFlagBinding) || !passed || passed->kind != RangeNodeBindingArgument) continue;
            RangeNode *root = passed->a;
            while (root && root->kind == RangeNodeMemberAccess) root = root->a;
            RangeNode *declaration = root && root->kind == RangeNodeName ? found(typer->key,root)->resolvedDeclaration : NULL;
            if (!declaration || inside(derived,declaration)) continue;
            RangeNode *outer = typer->key;
            typer->key = call->specialization;
            int writes = writesBinding(typer,parameter,function->a);
            typer->key = outer;
            if (!writes) continue;
            typeError(typer,node,"'%s' is derived; it cannot write '%s' by calling '%s'",derived->name,root->name,function->name);
            return 1;
        }
    }
    if (node->kind == RangeNodeCall && node->a && callWritesThrough(typer,derived,receiverOf(derived),node)) {
        // `Stepper(quantity: $count).bump()`: binding a state writes nothing; this call writes it.
        typeError(typer,node,"'%s' is derived; it cannot call '%s', which writes a state through a binding",
                  derived->name,found(typer->key,node->a)->resolvedDeclaration->name);
        return 1;
    }
    if (node->kind == RangeNodeAssign) {
        RangeNode *root = node->a;
        while (root && root->kind == RangeNodeMemberAccess) root = root->a;
        RangeNode *declaration = root && root->kind == RangeNodeName ? found(typer->key,root)->resolvedDeclaration : NULL;
        if (declaration && !inside(derived,declaration)) {
            typeError(typer,node,"'%s' is derived; it cannot write '%s'",derived->name,root->name);
            return 1;
        }
        int through = 0;
        (void)placeRoot(typer,node->a,&through);
        Roots roots = {.mode=RootsLocal,.block=derived,.body=derived,.owner=receiverOf(derived)};
        if (declaration && through && rooted(typer,&roots,root,0)) {
            typeError(typer,node,"'%s' is derived; it cannot write through the binding '%s' holds",derived->name,root->name);
            return 1;
        }
    }
    if (node->kind == RangeNodeCall && node->a && (node->a->kind == RangeNodeMemberAccess || node->a->kind == RangeNodeName)) {
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *function = call->resolvedDeclaration;
        if (function && function->kind == RangeNodeFunction && function->typeName && writes(typer,function,call->specialization)) {
            RangeNode *root = node->a->kind == RangeNodeMemberAccess ? node->a->a : NULL;
            while (root && root->kind == RangeNodeMemberAccess) root = root->a;
            RangeNode *declaration = root && root->kind == RangeNodeName ? found(typer->key,root)->resolvedDeclaration : NULL;
            if (node->a->kind == RangeNodeName) {
                typeError(typer,node,"'%s' is derived; it cannot call '%s', which changes its receiver",derived->name,function->name);
                return 1;
            }
            if (declaration && !inside(derived,declaration)) {
                typeError(typer,node,"'%s' is derived; it cannot write '%s' by calling '%s'",derived->name,root->name,function->name);
                return 1;
            }
        }
    }
    if (derivedWrites(typer,derived,node->a) || derivedWrites(typer,derived,node->b) || derivedWrites(typer,derived,node->c)
        || derivedWrites(typer,derived,found(typer->key,node)->lowered)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (derivedWrites(typer,derived,node->items[i])) return 1;
    return 0;
}

/* Whether `call`, typed under typer->key, of `function` performs an effect:
 * it calls a construct C or a library implements that belongs to no type,
 * a top-level @builtin or @extern construct, as print and warning are. The
 * rule exempts primitives the language marks @pure. A method C implements on a type,
 * as read and + are, computes and is not an effect. A construct whose
 * result has no values, as diagnostic's Never has none, ends the program as
 * a trap does: nothing it computes is ever kept or read, so it is allowed. */
static int effectCall(Typer *typer, RangeNode *call, RangeNode *function)
{
    return function && function->kind == RangeNodeFunction && (function->flags & (RangeFlagBuiltin | RangeFlagExtern))
        && !function->typeName && !function->owner && !appliesBuiltin(function,BuiltinPure) && !diverges(typer->key,call);
}

/* The functions one search has looked into, each under its key: one seen
 * before reaches no effect the search has not found, so recursion and
 * calls met on many paths are each looked at once. */
typedef struct { RangeNode **pairs; size_t count, capacity; } EffectSearch;

static int effectSeen(EffectSearch *search, RangeNode *declaration, RangeNode *key)
{
    for (size_t i = 0; i < search->count; i += 2)
        if (search->pairs[i] == declaration && search->pairs[i + 1] == key) return 1;
    if (search->count + 2 > search->capacity) {
        search->capacity = search->capacity ? search->capacity * 2 : 32;
        if (!(search->pairs = realloc(search->pairs,search->capacity * sizeof(*search->pairs)))) abort();
    }
    search->pairs[search->count++] = declaration;
    search->pairs[search->count++] = key;
    return 0;
}

static RangeNode *effectIn(Typer *, RangeNode *, EffectSearch *);

/* The first effect calling `node` reaches, typed under typer->key: in the
 * body of a function written in Range, under the call's specialization. A
 * construction runs nothing: a member's default calls no function. */
static RangeNode *effectOfCall(Typer *typer, RangeNode *node, EffectSearch *search)
{
    if (!node || node->kind != RangeNodeCall || !node->a) return NULL;
    RangeFacts *call = found(typer->key,node->a);
    RangeNode *callee = call->resolvedDeclaration, *outer = typer->key, *reached = NULL;
    if (callee && callee->kind == RangeNodeFunction && !(callee->flags & (RangeFlagBuiltin | RangeFlagExtern))) {
        if (effectSeen(search,callee,call->specialization)) return NULL;
        typer->key = call->specialization;
        reached = effectIn(typer,callee->a,search);
    }
    typer->key = outer;
    return reached;
}

/* The first effect `node` performs or reaches through what it calls. */
static RangeNode *effectIn(Typer *typer, RangeNode *node, EffectSearch *search)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return NULL;
    if (node->kind == RangeNodeCall && node->a) {
        RangeNode *callee = found(typer->key,node->a)->resolvedDeclaration;
        if (effectCall(typer,node,callee)) return callee;
        RangeNode *reached = effectOfCall(typer,node,search);
        if (reached) return reached;
    }
    RangeNode *reached = effectIn(typer,node->a,search);
    if (!reached) reached = effectIn(typer,node->b,search);
    if (!reached) reached = effectIn(typer,node->c,search);
    if (!reached) reached = effectIn(typer,found(typer->key,node)->lowered,search);
    for (size_t i = 0; !reached && i < node->itemCount; ++i) reached = effectIn(typer,node->items[i],search);
    return reached;
}

/* A derived value is computed from others and does nothing else: its
 * expression calls no effect, directly or through anything it calls, in
 * each specialization it is typed under. The first such call is reported. */
static int derivedEffects(Typer *typer, RangeNode *derived, RangeNode *node, EffectSearch *search)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return 0;
    if (node->kind == RangeNodeCall && node->a) {
        RangeNode *callee = found(typer->key,node->a)->resolvedDeclaration;
        if (effectCall(typer,node,callee)) {
            typeError(typer,node,"'%s' is derived; it cannot call '%s', which writes outside the program",derived->name,callee->name);
            return 1;
        }
        RangeNode *reached = effectOfCall(typer,node,search);
        if (reached) {
            typeError(typer,node,"'%s' is derived; it cannot call '%s', which reaches '%s'",derived->name,callee->name,reached->name);
            return 1;
        }
    }
    if (derivedEffects(typer,derived,node->a,search) || derivedEffects(typer,derived,node->b,search)
        || derivedEffects(typer,derived,node->c,search) || derivedEffects(typer,derived,found(typer->key,node)->lowered,search)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (derivedEffects(typer,derived,node->items[i],search)) return 1;
    return 0;
}

/* Whether `node`, typed under typer->key, does anything besides give a
 * value: it writes a place declared outside `within` (anywhere, when
 * `within` is NULL), gives one with $, performs an effect, may end the
 * program, or calls what C cannot see into, as a closure given by a caller
 * is. A call of a function written in Range is looked into, under the
 * call's specialization, with that function as `within`: what it writes of
 * its own is gone when it returns. A construction runs nothing. */
static int acts(Typer *typer, RangeNode *node, RangeNode *within, EffectSearch *search)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return 0;
    RangeNode *written = node->kind == RangeNodeAssign || node->kind == RangeNodeBindingArgument ? node->a : NULL;
    if (node->kind == RangeNodeCall && node->a) {
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *callee = call->resolvedDeclaration;
        if (!callee || (callee->kind != RangeNodeFunction && callee->kind != RangeNodeConstruct && callee->kind != RangeNodeEnum
                        && callee->kind != RangeNodeEnumCase)) return 1;
        if (diverges(typer->key,node) || effectCall(typer,node,callee)) return 1;
        if (callee->kind == RangeNodeFunction && (callee->flags & RangeFlagExtern)) return 1;
        if (callee->kind == RangeNodeFunction && (callee->flags & RangeFlagBuiltin)) {
            if (mutates(typer,callee,call->specialization)) {
                if (node->a->kind != RangeNodeMemberAccess) return 1; /* the receiver is the caller's own */
                written = node->a->a;
            }
        } else if (callee->kind == RangeNodeFunction && !effectSeen(search,callee,call->specialization)) {
            RangeNode *outer = typer->key;
            typer->key = call->specialization;
            int inner = acts(typer,callee->a,callee,search);
            typer->key = outer;
            if (inner) return 1;
        }
    }
    if (written) {
        RangeNode *root = written;
        while (root && root->kind == RangeNodeMemberAccess) root = root->a;
        RangeNode *declaration = root && root->kind == RangeNodeName ? found(typer->key,root)->resolvedDeclaration : NULL;
        if (!ownCollection(declaration) && (!within || !declaration || !inside(within,declaration))) return 1;
    }
    if (acts(typer,node->a,within,search) || acts(typer,node->b,within,search) || acts(typer,node->c,within,search)
        || acts(typer,found(typer->key,node)->lowered,within,search)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (acts(typer,node->items[i],within,search)) return 1;
    return 0;
}

static void checkMutations(Typer *typer, RangeNode *node)
{
    if (!node) return;
    RangeNode *within = typer->within;
    int closures = typer->closures;
    if (node->kind == RangeNodeFunction || !within || (node->kind == RangeNodeDerived && receiverOf(node))) typer->within = node;
    if (node->kind == RangeNodeClosure) typer->closures++;
    // A function's result outlives its body; a closure's goes to the call it runs in.
    if (node->kind == RangeNodeReturn && node->a && !typer->closures && typer->within->kind == RangeNodeFunction
        && holdsBinding(typer,found(typer->key,typer->within)->type)) {
        Roots roots = {.mode=RootsReturned,.body=typer->within->a,.owner=receiverOf(typer->within)};
        if (rooted(typer,&roots,node->a,0)) bindingEscape(typer,node,node->a);
    }
    if (node->kind == RangeNodeAssign && node->a && node->b
        && (holdsBinding(typer,found(typer->key,node->a)->type) || holdsBinding(typer,found(typer->key,node->b)->type)))
        storedBinding(typer,node,node->a,node->b);
    if (node->kind == RangeNodeCall && node->a && (node->a->kind == RangeNodeMemberAccess || node->a->kind == RangeNodeName)) {
        // A method that changes its receiver may keep what it is given there.
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *function = call->resolvedDeclaration;
        int method = function && function->kind == RangeNodeFunction && function->typeName
            && !(node->a->kind == RangeNodeMemberAccess && ownCollection(placeRoot(typer,node->a->a,NULL)));
        if (method && mutates(typer,function,call->specialization))
            for (size_t i = 0; i < node->itemCount; ++i) {
                RangeNode *passed = node->items[i] ? node->items[i]->a : NULL;
                if (!passed || passed->kind == RangeNodeBindingArgument || !holdsBinding(typer,found(typer->key,passed)->type)) continue;
                storedBinding(typer,passed,node->a->kind == RangeNodeMemberAccess ? node->a->a : NULL,passed);
            }
    }
    if (node->kind == RangeNodeCall && node->a) {
        // A function that writes a binding parameter may keep there what its other parameters hold.
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *function = call->resolvedDeclaration;
        RangeNode **inputs = function && function->kind == RangeNodeFunction && node->itemCount
            ? rangeArenaAllocate(typer->report->arena,node->itemCount * sizeof(*inputs)) : NULL;
        if (inputs) callInputs(function,node,inputs);
        for (size_t i = 0; inputs && i < node->itemCount; ++i) {
            RangeNode *into = node->items[i] ? node->items[i]->a : NULL;
            if (!inputs[i] || !(inputs[i]->flags & RangeFlagBinding) || !into || into->kind != RangeNodeBindingArgument
                || !holdsBinding(typer,found(typer->key,into->a)->type)) continue;
            RangeNode *outer = typer->key;
            typer->key = call->specialization;
            int writes = writesBinding(typer,inputs[i],function->a);
            typer->key = outer;
            for (size_t j = 0; writes && j < node->itemCount; ++j) {
                RangeNode *passed = node->items[j] ? node->items[j]->a : NULL;
                if (j == i || !passed || passed->kind == RangeNodeBindingArgument || !holdsBinding(typer,found(typer->key,passed)->type)) continue;
                storedBinding(typer,passed,into->a,passed);
            }
        }
    }
    if (node->kind == RangeNodeMemberAccess) {
        // A derived member that binds its receiver's state is read on a state, as a method that does is called on one.
        RangeFacts *access = found(typer->key,node);
        RangeNode *member = access->resolvedDeclaration, *type = found(typer->key,node->a)->type;
        if (member && member->kind == RangeNodeDerived && receiverOf(member) && type && type->kind == RangeNodeSpecialization
            && derivedBinds(typer,member,keyOf(type->resolvedDeclaration,type),0)) {
            int through = 0;
            RangeNode *declaration = placeRoot(typer,node->a,&through);
            if (!through && (!declaration || declaration->kind != RangeNodeState))
                typeError(typer,node,"'%s' binds its receiver's state, so the receiver must be declared with state",member->name);
        }
    }
    if (node->kind == RangeNodeExpressionStatement && node->integer >= 2 && node->a && node->a->kind == RangeNodeCall && node->a->a) {
        // `double(n: 2)` or `Book(author: "x")` on a line of its own: nothing is kept and nothing is done.
        EffectSearch search = {0};
        RangeNode *callee = found(typer->key,node->a->a)->resolvedDeclaration;
        if (callee && !acts(typer,node->a,NULL,&search))
            sourceDiagnostic(typer->report,node->a,1,"unused","nothing uses what '%s' gives, and the call changes nothing: it "
                             "writes no state and performs no effect",callee->name);
        free(search.pairs);
    }
    if (node->kind == RangeNodeDerived) {
        RangeNode *value = declarationValue(typer->key,node);
        int wrote = 0;
        if (value && value != node) wrote = derivedWrites(typer,node,value);
        for (size_t i = 0; value == node && !wrote && i < node->itemCount; ++i) wrote = derivedWrites(typer,node,node->items[i]);
        EffectSearch search = {0};
        if (!wrote && value && value != node) (void)derivedEffects(typer,node,value,&search);
        for (size_t i = 0; value == node && !wrote && i < node->itemCount; ++i) if (derivedEffects(typer,node,node->items[i],&search)) break;
        free(search.pairs);
    }
    if (node->kind == RangeNodeCall && node->a && node->a->kind == RangeNodeMemberAccess) {
        RangeFacts *call = found(typer->key,node->a);
        RangeNode *function = call->resolvedDeclaration;
        int refused = (found(typer->key,node->a->a)->found & RangeFlagTypeName) && !checkCalledType(typer,node);
        if (!refused && function && function->kind == RangeNodeFunction && mutates(typer,function,call->specialization)) {
            // A derived value along the way is computed, not a place to change.
            // A binding along the way changes its owner's state, which the binding's owner passed with $.
            RangeNode *root = node->a->a, *derived = NULL;
            int through = 0;
            for (; root && root->kind == RangeNodeMemberAccess; root = root->a) {
                RangeNode *step = found(typer->key,root)->resolvedDeclaration;
                if (step && step->kind == RangeNodeDerived && !through) derived = step;
                if (step && step->kind == RangeNodeBinding && !derived) through = 1;
            }
            RangeNode *declaration = root && root->kind == RangeNodeName ? found(typer->key,root)->resolvedDeclaration : NULL;
            if (declaration && declaration->kind == RangeNodeDerived && !through) derived = declaration;
            through |= !derived && bindingInput(declaration);
            if (through) {}
            else if (derived)
                typeError(typer,node,"'%s' changes its receiver, and '%s' is derived from other values; it is not changed",function->name,derived->name);
            else if (!declaration || declaration->kind != RangeNodeState)
                typeError(typer,node,"'%s' changes its receiver, which must be declared with state",function->name);
        }
    }
    checkMutations(typer,node->a); checkMutations(typer,node->b); checkMutations(typer,node->c);
    checkMutations(typer,found(typer->key,node)->lowered);
    for (size_t i = 0; i < node->itemCount; ++i) checkMutations(typer,node->items[i]);
    typer->within = within;
    typer->closures = closures;
}

/* The function `=` calls on values of a type: the `=` with a body the type
 * declares, written or emitted. Without one, `=` is C's built-in structural
 * comparison. */
RangeNode *equalityFunction(const RangeNode *type)
{
    RangeNode *function = operatorMeant(NULL,NULL,(RangeNode *)type,"=",1,NULL,NULL,NULL,NULL);
    return function && !(function->flags & RangeFlagBuiltin) ? function : NULL;
}

/* Whether `=` can compare values of `type`. A type with an equality function
 * calls it; any other type is compared structurally, which needs every
 * stored member, or every payload field, to be comparable in turn. A type
 * already being compared counts as comparable, so recursive enums are. On
 * failure, `why` says which field stops it. */
static int comparable(Typer *typer, RangeNode *type, RangeNode *seen, size_t depth, char *why, size_t size)
{
    char name[160]; describeType(name,sizeof(name),type);
    if (!type || type->kind != RangeNodeSpecialization) { snprintf(why,size,"%s is not a value type",name); return 0; }
    RangeNode *declaration = type->resolvedDeclaration, *function = equalityFunction(type);
    if (function) {
        // The `=` it calls is typed in its specialization, as a call would type it.
        if (keyOf(function->owner,type)) (void)typeOnDemand(typer,function,type);
        return 1;
    }
    // Sibling cases grow the set of types visited, not the recursion depth.
    for (size_t i = 0; i < seen->itemCount; ++i) if (seen->items[i] == type) return 1;
    if (depth == 64) { snprintf(why,size,"%s nests too deeply to compare",name); return 0; }
    rangeNodeAppend(typer->report->arena,seen,type);
    if (!layoutOf(typer,type,declaration)) { snprintf(why,size,"%s has no runtime layout",name); return 0; }
    if (type->scalarBits || bytesType(type)) return 1;
    char inner[512];
    if (type->variantTag) {
        for (size_t i = 0, k = 0; i < declaration->itemCount; ++i) {
            RangeNode *entry = declaration->items[i];
            if (entry->kind != RangeNodeEnumCase) continue;
            for (size_t j = 0; j < entry->itemCount; ++j, ++k) {
                if (comparable(typer,type->memberTypes[k],seen,depth + 1,inner,sizeof(inner))) continue;
                char field[160]; describeType(field,sizeof(field),type->memberTypes[k]);
                snprintf(why,size,"payload field '%s' of case '%s' is %s%s%s",entry->items[j]->name,entry->name,field,
                         type->memberTypes[k] && type->memberTypes[k]->kind == RangeNodeSpecialization ? ", and " : "",
                         type->memberTypes[k] && type->memberTypes[k]->kind == RangeNodeSpecialization ? inner : "");
                return 0;
            }
        }
        return 1;
    }
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        if (!type->memberOffsets || type->memberOffsets[i] == SIZE_MAX) continue;
        RangeNode *member = declaration->items[i];
        if (member->kind == RangeNodeDerived) continue; /* a kept result is not part of the value */
        if (member->flags & RangeFlagMany) {
            snprintf(why,size,"field '%s' of %s is @many storage, which the structural '=' does not compare",member->name,name);
            return 0;
        }
        if (member->kind == RangeNodeBinding) {
            snprintf(why,size,"field '%s' of %s is a binding, which the structural '=' does not compare",member->name,name);
            return 0;
        }
        if (comparable(typer,type->memberTypes[i],seen,depth + 1,inner,sizeof(inner))) continue;
        char field[160]; describeType(field,sizeof(field),type->memberTypes[i]);
        snprintf(why,size,"field '%s' is %s, and %s",member->name,field,inner);
        return 0;
    }
    return 1;
}

static void checkEqualities(Typer *typer)
{
    while (typer->equalityChecked < typer->equalityCount) {
        size_t i = typer->equalityChecked++;
        RangeNode *type = typer->equalities[i].type;
        if (abstractType(type)) continue; /* compared per use */
        RangeNode seen = {0};
        char why[512], name[160];
        if (comparable(typer,type,&seen,0,why,sizeof(why))) {
            if (!equalityFunction(type))
                sourceDiagnostic(typer->report,typer->equalities[i].at,1,"C-implementation","'=' here is C's built-in structural comparison: "
                    "every stored member, or the case then its payload fields; it is emitted only for the types a program compares");
            continue;
        }
        describeType(name,sizeof(name),type);
        typer->key = typer->equalities[i].key;
        typeError(typer,typer->equalities[i].at,"'=' cannot compare %s: %s",name,why);
        typer->key = NULL;
    }
}

/* The integer and boolean literal rules select the default integer and the
 * condition type; C names neither. */
static RangeNode *literalFamily(Typer *typer, const char *spelling)
{
    for (size_t u = 0; u < typer->report->count; ++u) for (size_t i = 0; i < typer->report->units[u]->itemCount; ++i) {
        RangeNode *macro = typer->report->units[u]->items[i];
        if (macro->kind != RangeNodeMacro || !macro->literalPattern || !macro->literalDefault) continue;
        if (literalMatch(typer->vm,macro,macro->literalPattern,spelling)) return macro->literalDefault;
    }
    return NULL;
}

/* ---- written code ----
 * Written code is read once and never changed: what the compiler finds lives
 * beside it. Each leaf declaration, a function, a macro, the entry block, a
 * member, an enum case, or a construct's generics, is kept with the hash of
 * what was written when it is read: parsed units before any macro runs, and
 * what a #graph block or an extension adds as it joins. The #graph door adds
 * declarations to units and constructs, never inside a leaf. */
void noteWritten(Typer *typer, RangeNode *node)
{
    if (!node || node->kind == RangeNodeExtension) return; /* its members are kept where they land */
    if (node->kind == RangeNodeUnit || node->kind == RangeNodeConstruct || node->kind == RangeNodeEnum) {
        noteWritten(typer,node->generics);
        for (size_t i = 0; i < node->itemCount; ++i) noteWritten(typer,node->items[i]);
        return;
    }
    if (typer->writtenCount == typer->writtenCapacity) {
        typer->writtenCapacity = typer->writtenCapacity ? typer->writtenCapacity * 2 : 256;
        void *grown = rangeArenaAllocate(typer->report->arena,typer->writtenCapacity * sizeof(*typer->written));
        if (typer->writtenCount) memcpy(grown,typer->written,typer->writtenCount * sizeof(*typer->written));
        typer->written = grown;
    }
    typer->written[typer->writtenCount].node = node;
    typer->written[typer->writtenCount++].hash = rangeWrittenHash(node);
}

/* The first leaf declaration, in `path` or anywhere, whose written code
 * changed after it was read; NULL when none did. */
static RangeNode *writtenChanged(Typer *typer, const char *path)
{
    for (size_t i = 0; i < typer->writtenCount; ++i) {
        RangeNode *node = typer->written[i].node;
        if ((!path || same(node->path,path)) && rangeWrittenHash(node) != typer->written[i].hash) return node;
    }
    return NULL;
}

/* A change to written code is C's mistake, reported where it was written. */
void diagnoseWritten(Typer *typer)
{
    RangeNode *changed = writtenChanged(typer,NULL);
    if (changed) sourceDiagnostic(typer->report,changed,0,"internal","C changed %s%s%s%s after reading it",
        rangeNodeKindName(changed->kind),changed->name ? " '" : "",changed->name ? changed->name : "",changed->name ? "'" : "");
}

Typer *newTyper(SourceReport *report, Resolver *vm)
{
    Typer *typer = rangeArenaAllocate(report->arena,sizeof(*typer));
    *typer = (Typer){.report=report,.vm=vm};
    typer->specializations = rangeNodeCreate(report->arena,RangeNodeBlock,"<compiler>",1,1);
    typer->instances = rangeNodeCreate(report->arena,RangeNodeBlock,"<compiler>",1,1);
    typer->faces = rangeNodeCreate(report->arena,RangeNodeBlock,"<compiler>",1,1);
    typer->unions = rangeNodeCreate(report->arena,RangeNodeBlock,"<compiler>",1,1);
    typer->functionTypes = rangeNodeCreate(report->arena,RangeNodeBlock,"<compiler>",1,1);
    typer->deferred = rangeNodeCreate(report->arena,RangeNodeType,"<compiler>",1,1);
    typer->deferred->name = "a value known at macro time";
    return typer;
}

/* What the language's declarations give the typer before any macro runs:
 * the integer default and the condition type. */
void typerLanguage(Typer *typer)
{
    SourceReport *report = typer->report;
    typer->integer = literalFamily(typer,"0");
    typer->boolean = literalFamily(typer,"true");
    if (typer->boolean) typer->booleanType = specialize(typer,NULL,typer->boolean,NULL,NULL,typer->boolean);
    if (typer->boolean && typer->boolean->kind == RangeNodeEnum) {
        // Conditions branch on zero, and comparisons produce 0 or 1: the
        // condition enum's false case is tag 0 and its true case tag 1.
        RangeNode *no = enumCase(typer->boolean,"false"), *yes = enumCase(typer->boolean,"true");
        if (!no || !yes || no->integer != 0 || yes->integer != 1 || enumPayloads(typer->boolean))
            sourceDiagnostic(report,typer->boolean,0,"layout","%s is the condition type, so it needs case false, then case true, without payloads",
                typer->boolean->name);
    }
}

/* ---- typing on demand ----
 * Macro time runs code before typing in order reaches it: a function is
 * typed when it is first called, a construct's members when it is first
 * constructed, a member when `.value` reads its initializer, and a macro's
 * body when it is first applied. A generic declaration's members and
 * methods are typed this way at any time, per specialization, as they are
 * used. Each is typed once, from the top level, in the scopes it is
 * declared in. Typing sees the program as it stands then: code typed before
 * a later round emits what it names reports it missing, and keeps that
 * report. */

/* The scopes a declaration sees around it, innermost first: the constructs
 * and enums enclosing it, then its unit; NULL when no unit holds it. */
static SourceScope *enclosingScope(Typer *typer, RangeNode *declaration, SourceScope scopes[33])
{
    RangeNode *chain[32];
    for (size_t u = 0; u < typer->report->count; ++u) {
        size_t count = 0;
        if (!enclosing(typer->report->units[u],declaration,chain,&count,32)) continue;
        scopes[count] = (SourceScope){.owner=typer->report->units[u]};
        for (size_t i = count; i-- > 0;) scopes[i] = (SourceScope){.owner=chain[i],.parent=&scopes[i + 1]};
        return &scopes[0];
    }
    return NULL;
}

/* A function, before it is called or runs: typed in its owner's own
 * specialization, as typing in order types it, or, a method of a generic
 * declaration, in its receiver's specialization, under that key, the first
 * time it is used there. Code that does not type does not run at macro
 * time. Returns the key it is typed under. */
RangeNode *typeOnDemand(Typer *typer, RangeNode *function, RangeNode *receiver)
{
    RangeNode *key = keyOf(function->owner,receiver);
    if (!(found(key,function)->found & RangeFlagTyped)) {
        SourceScope scopes[33];
        size_t errors = typer->report->errors;
        TyperContext outer = typerTop(typer);
        typer->key = key;
        typeFunction(typer,enclosingScope(typer,function,scopes),function,
                     key ? receiver : function->owner ? ownSpecialization(typer,function->owner) : NULL);
        if (typer->report->errors != errors) finding(typer,function)->found |= RangeFlagInvalid;
        typerRestore(typer,outer);
    }
    return key;
}

/* A member whose initializer `.value` reads: a non-generic construct's, in
 * its own specialization; only a construct's members are typed on their own. */
void typeValueOnDemand(Typer *typer, RangeNode *member)
{
    SourceScope scopes[33], *scope = member->found & RangeFlagTyped ? NULL : enclosingScope(typer,member,scopes);
    RangeNode *own = scope && scope->owner->kind == RangeNodeConstruct ? ownSpecialization(typer,scope->owner) : NULL;
    if (own) (void)memberTypeIn(typer,own,member);
}

/* A macro's body, before its first application runs it. Returns whether it may run. */
int typeMacroOnDemand(Typer *typer, RangeMacroApplication *app)
{
    RangeNode *macro = app->declaration;
    if (!(macro->found & RangeFlagTyped)) {
        SourceScope unit = {.owner=app->unit};
        TyperContext outer = typerTop(typer);
        typeMacro(typer,&unit,macro,1);
        typerRestore(typer,outer);
    }
    return !(macro->found & RangeFlagInvalid);
}

/* An application's arguments, before it first runs, or after macro time
 * for one that never runs: typed as a call's are, against the parameters of
 * the macro it selected, where the application is written: in the scopes
 * around its target, never the target's own. They run at macro time, so a
 * type's name is a value there. Returns whether they typed. */
int typeApplicationOnDemand(Typer *typer, RangeMacroApplication *app)
{
    if (!app->argued) {
        RangeNode *macro = app->declaration;
        if (isBuiltin(macro,BuiltinLiteral) && app->target->kind == RangeNodeConstruct) {
            size_t before = typer->report->errors;
            checkStructuredLiteral(typer,app);
            app->argued = typer->report->errors == before ? 1 : -1;
            return app->argued == 1;
        }
        SourceScope written[33], declared[33], unit = {.owner=app->unit};
        // A parameter's applications are written in its function's
        // signature, so they see the function's own generics.
        RangeNode *function = app->target->kind == RangeNodeParameter ? app->target->owner : NULL;
        SourceScope *scope = enclosingScope(typer,function ? function : app->target,written), within;
        if (function) { within = (SourceScope){.owner=function,.parent=scope}; scope = &within; }
        SourceScope signature = {.owner=macro,.parent=enclosingScope(typer,macro,declared)};
        size_t errors = typer->report->errors;
        TyperContext outer = typerTop(typer);
        typer->arguments = 1;
        typeArguments(typer,scope ? scope : &unit,app->attribute,macro,1,&signature,NULL,NULL);
        typerRestore(typer,outer);
        app->argued = typer->report->errors == errors ? 1 : -1;
    }
    return app->argued == 1;
}

/* The arguments of applications that never ran, such as @literal's. */
static void typeApplications(Typer *typer, RangeNode *declaration)
{
    for (size_t i = 0; declaration->c && i < declaration->c->itemCount; ++i)
        if (declaration->c->items[i]->kind == RangeNodeAttribute && declaration->c->items[i]->macroApplication)
            (void)typeApplicationOnDemand(typer,declaration->c->items[i]->macroApplication);
    if (declaration->kind == RangeNodeConstruct || declaration->kind == RangeNodeEnum || declaration->kind == RangeNodeFunction)
        for (size_t i = 0; i < declaration->itemCount; ++i) typeApplications(typer,declaration->items[i]);
}

/* Type the program, after macro time: what macros left untyped, and the
 * checks that need every declaration. The typer is kept for code
 * generation, which lays out the types it meets. */
void typeCheck(Typer *typer)
{
    SourceReport *report = typer->report;
    Resolver *vm = typer->vm;
    if (setjmp(vm->failure) != 0) { sourceDiagnostic(report,NULL,0,"type","%s",vm->error); return; }
    // The entry block returns the default integer: the process exit status.
    RangeNode *status = typer->integer ? specialize(typer,NULL,typer->integer,NULL,NULL,typer->integer) : NULL;
    for (size_t u = 0; u < report->count; ++u) {
        SourceScope unit = {.owner=report->units[u]};
        for (size_t i = 0; i < report->units[u]->itemCount; ++i) {
            RangeNode *item = report->units[u]->items[i];
            if (item->kind == RangeNodeConstruct) typeConstruct(typer,&unit,item);
            else if (item->kind == RangeNodeEnum) typeEnum(typer,&unit,item);
            else if (item->kind == RangeNodeMacro) typeMacro(typer,&unit,item,0); /* never applied */
            else if (item->kind == RangeNodeFunction && genericTemplate(item)) (void)checkOnce(typer,item);
            else if (item->kind == RangeNodeFunction) {
                typeFunction(typer,&unit,item,NULL);
                if (appliesBuiltin(item,BuiltinIteration))
                    typeError(typer,item,"@iteration function '%s' must be a method of the type it iterates",item->name);
                if (appliesBuiltin(item,BuiltinInsertion))
                    typeError(typer,item,"@insertion function '%s' must be a method of the type it adds to",item->name);
                if (same(item->name,"="))
                    typeError(typer,item,"'=' must be declared on the type it compares, in the type or an extension of it");
                else if (operatorName(item->name))
                    typeError(typer,item,"'%s' must be declared on the type of its left operand, in the type or an extension of it",item->name);
            }
            else if (item->kind == RangeNodeMain && !(item->found & RangeFlagTyped)) {
                item->found |= RangeFlagTyped;
                item->type = status;
                if (!item->c || !item->c->itemCount)
                    typeError(typer,item,"a top-level block is run by the macro applied to it; none is applied");
                int spliced = 0;
                for (size_t j = 0; item->c && j < item->c->itemCount; ++j) {
                    RangeMacroApplication *app = item->c->items[j]->macroApplication;
                    if (app && app->splicedBody) spliced = 1;
                }
                if (spliced && !appliesBuiltin(item,BuiltinMain)) continue;
                // A block is run by @main, or where its macro writes it: one taken by nothing never runs.
                if (!spliced && !appliesBuiltin(item,BuiltinMain) && item->c && item->c->itemCount)
                    typeError(typer,item,"nothing runs this block: @%s takes nothing from it, and only @main runs a block as it is",
                              item->c->items[0]->name);
                typer->output = status;
                typer->entryBlock = appliesBuiltin(item,BuiltinMain) ? item->a : NULL;
                typer->entrySlot = NULL;
                typeBlock(typer,&unit,item->a,NULL,status);
                typer->entryBlock = NULL;
                typer->output = NULL;
            }
        }
    }
    for (size_t u = 0; u < report->count; ++u)
        for (size_t i = 0; i < report->units[u]->itemCount; ++i) typeApplications(typer,report->units[u]->items[i]);
    drainLaws(typer); /* the specializations and literals typing met */
    for (size_t u = 0; u < report->count; ++u) checkOverloads(typer,report->units[u]);
    checkEqualities(typer);
    // Every type the program mentions is typed in its specialization and
    // gets a layout, or a reason it has none.
    for (size_t i = 0; i < typer->specializations->itemCount; ++i) {
        RangeNode *specialization = typer->specializations->items[i], *declaration = specialization->resolvedDeclaration;
        if (keyOf(declaration,specialization)) typeLaws(typer,declaration,specialization);
        if (abstractType(specialization)) continue; /* a body checked once: each use has its own layout */
        if (specialization->layout == 2 || layoutOf(typer,specialization,declaration) || specialization->integer) continue;
        char name[160]; describeType(name,sizeof(name),specialization);
        sourceDiagnostic(report,declaration,0,"layout","%s has no layout",name);
    }
    // Every body as it was typed: in place, per generic function
    // specialization, and per specialization of a generic declaration.
    for (size_t u = 0; u < report->count; ++u) checkMutations(typer,report->units[u]);
    for (size_t i = 0; i < typer->instances->itemCount; ++i) {
        typer->key = typer->instances->items[i];
        checkMutations(typer,typer->key->resolvedDeclaration);
    }
    for (size_t i = 0; i < typer->specializations->itemCount; ++i) {
        RangeNode *declaration = typer->specializations->items[i]->resolvedDeclaration;
        typer->key = keyOf(declaration,typer->specializations->items[i]);
        for (size_t j = 0; typer->key && j < declaration->itemCount; ++j)
            if ((declaration->items[j]->kind == RangeNodeFunction || declaration->items[j]->kind == RangeNodeDerived)
                && (found(typer->key,declaration->items[j])->found & RangeFlagTyped))
                checkMutations(typer,declaration->items[j]);
    }
    typer->key = NULL;
    drainLaws(typer); /* the specializations comparing and layout met */
    // Every body is typed, so what each derived member reads and which
    // states are held by a binding are known: each layout is computed again,
    // now with the results it keeps.
    typer->keeping = 1;
    for (size_t i = 0; i < typer->specializations->itemCount; ++i) {
        RangeNode *specialization = typer->specializations->items[i];
        if (specialization->layout == 2 && (specialization->size || specialization->alignment)) specialization->layout = 0;
    }
    for (size_t i = 0; i < typer->specializations->itemCount; ++i) {
        RangeNode *specialization = typer->specializations->items[i];
        if (!specialization->layout && !abstractType(specialization)) (void)layoutOf(typer,specialization,specialization->resolvedDeclaration);
    }
}

/* Whether `function`, as typed under `key`, changes its receiver. */
int changesReceiver(Typer *typer, RangeNode *function, RangeNode *key) { return mutates(typer,function,key); }

/* Whether `function`, as typed under `key`, writes the state its binding `parameter` is passed. */
int changesBinding(Typer *typer, RangeNode *function, RangeNode *key, RangeNode *parameter)
{
    if (!function->a) return 1; /* no body to read: it may */
    RangeNode *outer = typer->key;
    typer->key = key;
    int writes = writesBinding(typer,parameter,function->a);
    typer->key = outer;
    return writes;
}

/* ---- what may write a place ----
 * What runs may write the place a value was read from, what holds it, or a
 * part of it: `a.count: 5` writes `a.count` and `a`, not `b` nor `a.notes`. */

/* A place by the declarations of its path: `a.count` is a, count; a member
 * of the running method's receiver, named alone, starts at that receiver. */
typedef struct {
    RangeNode *path[16]; size_t count;
    int own;     /* it starts at the receiver, which path leaves out */
    int state;   /* it starts at a state, which a binding may name */
    int through; /* it goes through a binding, or cannot be followed: whatever is written may be it */
} Place;

static Place placeOf(Typer *typer, RangeNode *owner, RangeNode *node)
{
    Place place = {0};
    if (node && found(typer->key,node)->found & RangeFlagTypeName) { place.path[place.count++] = node; return place; } /* a type, never written */
    RangeNode *steps[16];
    for (; node && node->kind == RangeNodeMemberAccess; node = node->a) {
        RangeFacts *facts = found(typer->key,node);
        RangeNode *step = facts->resolvedDeclaration;
        if (facts->lowered || !step || (step->kind != RangeNodeLet && step->kind != RangeNodeState) || place.count == 15) { place.through = 1; return place; }
        steps[place.count++] = step;
    }
    RangeFacts *facts = node && node->kind == RangeNodeName ? found(typer->key,node) : NULL;
    RangeNode *root = facts && !facts->lowered ? facts->resolvedDeclaration : NULL;
    if (!root || root->kind == RangeNodeDerived || bindingInput(root)) { place.through = 1; return place; }
    place.own = root->kind == RangeNodeFunction || memberOf(owner,root); /* a sibling's name stands for the receiver itself */
    place.state = place.own || root->kind == RangeNodeState;
    if (root->kind != RangeNodeFunction) steps[place.count++] = root;
    for (size_t i = 0; i < place.count; ++i) place.path[i] = steps[place.count - 1 - i];
    return place;
}

/* Whether writing `written` changes `place`: one path is the start of the other. */
static int placesMeet(const Place *place, const Place *written)
{
    if (place->through || (written->through && place->state)) return 1;
    if (written->through || place->own != written->own) return 0;
    for (size_t i = 0; i < place->count && i < written->count; ++i) if (place->path[i] != written->path[i]) return 0;
    return 1;
}

static int mayWriteIn(Typer *typer, RangeNode *owner, const Place *place, RangeNode *node)
{
    if (!node || node->kind == RangeNodeFunction || node->kind == RangeNodeConstruct) return 0;
    Place written, unknown = {.through=1};
    if (node->kind == RangeNodeAssign && (written = placeOf(typer,owner,node->a), placesMeet(place,&written))) return 1;
    if (node->kind == RangeNodeName) {
        // A closure the running function was given, called here or given on: it writes what it was written beside.
        RangeNode *named = found(typer->key,node)->resolvedDeclaration;
        if (named && named->kind == RangeNodeParameter && (named->flags & RangeFlagFunction) && placesMeet(place,&unknown)) return 1;
    }
    RangeFacts *call = node->kind == RangeNodeCall && node->a ? found(typer->key,node->a) : NULL;
    RangeNode *callee = call ? call->resolvedDeclaration : NULL;
    if (callee && callee->kind == RangeNodeFunction) {
        RangeNode *receiver = node->a->kind == RangeNodeMemberAccess ? node->a->a : callee->typeName ? node->a : NULL;
        RangeNode *root = receiver;
        while (root && root->kind == RangeNodeMemberAccess) root = root->a;
        // What a call or a list gives is no place: only what it binds is written through it.
        if (root && root->kind == RangeNodeName && mutates(typer,callee,call->specialization)
            && (written = placeOf(typer,owner,receiver), placesMeet(place,&written))) return 1;
        int binds = receiver && (receiver == node->a || holdsBinding(typer,found(typer->key,receiver)->type));
        RangeNode **inputs = rangeArenaAllocate(typer->report->arena,(node->itemCount ? node->itemCount : 1) * sizeof(*inputs));
        callInputs(callee,node,inputs);
        for (size_t i = 0; i < node->itemCount; ++i) {
            RangeNode *given = node->items[i]->a, *value = given && given->kind == RangeNodeBindingArgument ? given->a : given;
            if (!value) continue;
            if (value != given && inputs[i] && changesBinding(typer,callee,call->specialization,inputs[i])
                && (written = placeOf(typer,owner,value), placesMeet(place,&written))) return 1;
            binds |= holdsBinding(typer,found(typer->key,value)->type);
        }
        if (binds && placesMeet(place,&unknown) && throughBinding(typer,callee,call->specialization)) return 1;
    }
    if (mayWriteIn(typer,owner,place,node->a) || mayWriteIn(typer,owner,place,node->b) || mayWriteIn(typer,owner,place,node->c)
        || mayWriteIn(typer,owner,place,found(typer->key,node)->lowered)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (mayWriteIn(typer,owner,place,node->items[i])) return 1;
    return 0;
}

/* Whether running `node`, in a body typed under `key` whose receiver is an
 * `owner`, may write `place`; the name of a sibling method called stands
 * for the receiver, and NULL for a place that cannot be followed. */
int mayWrite(Typer *typer, RangeNode *key, RangeNode *owner, RangeNode *place, RangeNode *node)
{
    RangeNode *outer = typer->key;
    typer->key = key;
    Place held = placeOf(typer,owner,place);
    int writes = mayWriteIn(typer,owner,&held,node);
    typer->key = outer;
    return writes;
}

/* Whether a value of `type` holds a binding, itself or in a member. */
int holdsState(Typer *typer, RangeNode *type) { return holdsBinding(typer,type); }

/* Whether `=` compares values of `type`. */
int compares(Typer *typer, RangeNode *type)
{
    RangeNode seen = {0};
    char why[512];
    // Checking a kept result can be the first use of a generic `=`. Its
    // body may demand further comparisons after ordinary typing finished.
    int result = comparable(typer,type,&seen,0,why,sizeof(why));
    checkEqualities(typer);
    return result;
}
