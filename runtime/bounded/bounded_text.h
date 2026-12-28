#ifndef SURU_BOUNDED_TEXT_H
#define SURU_BOUNDED_TEXT_H

#include <stddef.h>

/* SURU 0.17 bounded Text descriptor and UTF-8 view helpers.
 * Internal allocation-free ABI; public legacy runtime ABI is unchanged. */
typedef struct SuruBoundedText {
    const unsigned char *bytes;
    long long byte_len;
    long long scalar_len;
    long long capacity;
    long long kind; /* 1=static literal, 2=stack-owned, 3=view */
} SuruBoundedText;

int suru_bounded_text_try_validate(const SuruBoundedText *t);
int suru_bounded_text_try_validate_full(const SuruBoundedText *t);
int suru_bounded_text_try_len(const SuruBoundedText *t, long long *out);
int suru_bounded_text_try_byte_len(const SuruBoundedText *t, long long *out);
int suru_bounded_text_try_at(const SuruBoundedText *t, long long index,
                             SuruBoundedText *out);
int suru_bounded_text_try_char_at_byte(const SuruBoundedText *t,
                                       long long offset,
                                       SuruBoundedText *out);
int suru_bounded_text_try_advance(const SuruBoundedText *t, long long offset,
                                  long long *out);
int suru_bounded_text_try_equal(const SuruBoundedText *a,
                                const SuruBoundedText *b, long long *out);
int suru_bounded_text_try_join(const SuruBoundedText *a,
                               const SuruBoundedText *b,
                               unsigned char *buf, long long cap,
                               SuruBoundedText *out);
int suru_bounded_text_try_of_int(long long value, unsigned char *buf,
                                 long long cap, SuruBoundedText *out);
int suru_bounded_text_try_of_bool(long long value, unsigned char *buf,
                                  long long cap, SuruBoundedText *out);
int suru_bounded_text_try_copy(SuruBoundedText *dst, const SuruBoundedText *src);

void suru_bounded_text_validate(const SuruBoundedText *t);
void suru_bounded_text_validate_full(const SuruBoundedText *t);
long long suru_bounded_text_len(const SuruBoundedText *t);
long long suru_bounded_text_byte_len(const SuruBoundedText *t);
void suru_bounded_text_at(const SuruBoundedText *t, long long index,
                          SuruBoundedText *out);
void suru_bounded_text_char_at_byte(const SuruBoundedText *t, long long offset,
                                    SuruBoundedText *out);
long long suru_bounded_text_advance(const SuruBoundedText *t, long long offset);
long long suru_bounded_text_equal(const SuruBoundedText *a,
                                  const SuruBoundedText *b);
void suru_bounded_text_join(const SuruBoundedText *a, const SuruBoundedText *b,
                            unsigned char *buf, long long cap,
                            SuruBoundedText *out);
void suru_bounded_text_of_int(long long value, unsigned char *buf,
                              long long cap, SuruBoundedText *out);
void suru_bounded_text_of_bool(long long value, unsigned char *buf,
                               long long cap, SuruBoundedText *out);
void suru_bounded_text_copy(SuruBoundedText *dst, const SuruBoundedText *src);
void suru_bounded_show_text(const SuruBoundedText *t);

#endif /* SURU_BOUNDED_TEXT_H */
