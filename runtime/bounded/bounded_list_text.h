#ifndef SURU_BOUNDED_LIST_TEXT_H
#define SURU_BOUNDED_LIST_TEXT_H

#include "bounded_text.h"

/* SURU 0.19 bounded List of Text runtime (allocation-free, internal ABI).
 *
 * Storage layout (8-byte aligned):
 *   byte 0..7    length  (int64)
 *   byte 8..15   capacity (int64)
 *   byte 16..    inline SuruBoundedText descriptors, 40 bytes each
 *
 * The list owns only its descriptor storage; it never copies or frees the
 * backing bytes referenced by descriptors. */
int suru_bounded_list_text_try_init(void *storage, long long cap,
                                    const SuruBoundedText *values,
                                    long long count);
int suru_bounded_list_text_try_len(const void *storage, long long *out);
int suru_bounded_list_text_try_at(const void *storage, long long index,
                                  SuruBoundedText *out);
int suru_bounded_list_text_try_append(void *storage,
                                      const SuruBoundedText *value);
int suru_bounded_list_text_try_replace(void *storage, long long index,
                                       const SuruBoundedText *value);
int suru_bounded_list_text_try_remove(void *storage, long long index);
int suru_bounded_list_text_try_equal(const void *a, const void *b,
                                     long long *out);

void suru_bounded_list_text_init(void *storage, long long cap,
                                 const SuruBoundedText *values,
                                 long long count);
long long suru_bounded_list_text_len(const void *storage);
void suru_bounded_list_text_at(const void *storage, long long index,
                               SuruBoundedText *out);
void suru_bounded_list_text_append(void *storage,
                                   const SuruBoundedText *value);
void suru_bounded_list_text_replace(void *storage, long long index,
                                    const SuruBoundedText *value);
void suru_bounded_list_text_remove(void *storage, long long index);
long long suru_bounded_list_text_equal(const void *a, const void *b);

#endif /* SURU_BOUNDED_LIST_TEXT_H */
