#ifndef SURU_TYPES_H
#define SURU_TYPES_H

/*
 * SURU type representation (0.5).
 *
 * A SuruType is an interned handle to an immutable type descriptor owned by
 * a process-wide type table (descriptors live for the compilation and are
 * never freed individually; the table is bounded by the distinct types a
 * program mentions). Equality is handle equality.
 *
 * Scalars are canonical singletons; collections are recursive:
 *   Int, Text, Bool, Nothing, Error
 *   List of T, Set of T, Map of K to V
 *
 * Programs using RECURSIVE types are rejected separately (the type grammar
 * only builds finite trees here), so every value type is finite.
 */

#include <stddef.h>

typedef struct SuruTypeDesc *SuruType;

typedef enum {
    SURU_TYPE_NONE,   /* internal sentinel: no value / not applicable */
    SURU_TYPE_INT,
    SURU_TYPE_TEXT,
    SURU_TYPE_BOOL,
    SURU_TYPE_NOTHING,
    SURU_TYPE_ERROR,
    SURU_TYPE_LIST,
    SURU_TYPE_SET,
    SURU_TYPE_MAP
} SuruTypeKind;

struct SuruTypeDesc {
    SuruTypeKind kind;
    SuruType a; /* list/set element; map key */
    SuruType b; /* map value */
};

/* Canonical scalar handles. */
extern const struct SuruTypeDesc suru_type_none_desc;
extern const struct SuruTypeDesc suru_type_int_desc;
extern const struct SuruTypeDesc suru_type_text_desc;
extern const struct SuruTypeDesc suru_type_bool_desc;
extern const struct SuruTypeDesc suru_type_nothing_desc;
extern const struct SuruTypeDesc suru_type_error_desc;

#define TYPE_NONE    ((SuruType)&suru_type_none_desc)
#define TYPE_INT     ((SuruType)&suru_type_int_desc)
#define TYPE_TEXT    ((SuruType)&suru_type_text_desc)
#define TYPE_BOOL    ((SuruType)&suru_type_bool_desc)
#define TYPE_NOTHING ((SuruType)&suru_type_nothing_desc)
#define TYPE_ERROR   ((SuruType)&suru_type_error_desc)

/* Constructors (interned). */
SuruType suru_type_list(SuruType element);
SuruType suru_type_set(SuruType element);
SuruType suru_type_map(SuruType key, SuruType value);

/* Predicates and accessors. */
SuruTypeKind suru_type_kind(SuruType type);
int suru_type_is_list(SuruType type);
int suru_type_is_set(SuruType type);
int suru_type_is_map(SuruType type);
int suru_type_is_collection(SuruType type);
int suru_type_is_scalar(SuruType type);   /* Int, Text, Bool */
int suru_type_is_value(SuruType type);    /* scalar or collection */
int suru_type_is_reference(SuruType type);/* collection or Text */
SuruType suru_type_element(SuruType type);/* list/set element */
SuruType suru_type_key(SuruType type);
SuruType suru_type_value(SuruType type);

/* Human-readable form, e.g. "List of Map of Text to Int". */
const char *suru_type_to_string(SuruType type);

/* Parse the canonical spelling back to an interned type. Returns NULL on a
 * malformed or unknown type name. */
SuruType suru_type_from_string(const char *text);

#endif /* SURU_TYPES_H */
