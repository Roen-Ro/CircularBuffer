#include "CircularBuffer.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Simple linear FIFO model used as an independent reference. */
typedef struct {
    size_t cap;
    size_t len;
    unsigned char *data;
} RefQueue;

static void ref_init(RefQueue *q, size_t cap)
{
    q->cap = cap;
    q->len = 0;
    q->data = (unsigned char *)malloc(cap ? cap : 1);
}

static void ref_free(RefQueue *q)
{
    free(q->data);
    q->data = NULL;
    q->cap = 0;
    q->len = 0;
}

static void ref_push(RefQueue *q, const unsigned char *src, size_t n)
{
    if(n == 0 || q->cap == 0)
        return;
    if(n >= q->cap)
    {
        memcpy(q->data, src + (n - q->cap), q->cap);
        q->len = q->cap;
        return;
    }
    if(q->len + n > q->cap)
    {
        size_t drop = (q->len + n) - q->cap;
        memmove(q->data, q->data + drop, q->len - drop);
        q->len -= drop;
    }
    memcpy(q->data + q->len, src, n);
    q->len += n;
}

static size_t ref_read(const RefQueue *q, size_t n, unsigned char *out)
{
    if(q->len == 0 || n == 0)
        return 0;
    size_t k = (n < q->len) ? n : q->len;
    if(out)
        memcpy(out, q->data, k);
    return k;
}

static size_t ref_pop(RefQueue *q, size_t n, unsigned char *out)
{
    size_t k = ref_read(q, n, out);
    if(k > 0)
    {
        memmove(q->data, q->data + k, q->len - k);
        q->len -= k;
    }
    return k;
}

static void check_read_or_pop(CircularBuffer cb, RefQueue *rq, size_t req, bool do_pop, bool null_out, const char *label)
{
    unsigned char buf_cb[1088];
    unsigned char buf_ref[1088];
    memset(buf_cb, 0x5A, sizeof(buf_cb));
    memset(buf_ref, 0x5A, sizeof(buf_ref));

    unsigned char *out_cb = null_out ? NULL : (buf_cb + 16);
    unsigned char *out_ref = null_out ? NULL : (buf_ref + 16);

    size_t got_cb = do_pop ? CircularBufferPop(cb, req, out_cb)
                           : CircularBufferRead(cb, req, out_cb);
    size_t got_ref = do_pop ? ref_pop(rq, req, out_ref)
                            : ref_read(rq, req, out_ref);

    if(got_cb != got_ref)
    {
        fprintf(stderr, "FAIL [%s]: %s req=%zu got=%zu expected=%zu\n",
                label, do_pop ? "pop" : "read", req, got_cb, got_ref);
        exit(1);
    }
    if(CircularBufferGetDataSize(cb) != rq->len)
    {
        fprintf(stderr, "FAIL [%s]: dataSize=%zu expected=%zu\n",
                label, CircularBufferGetDataSize(cb), rq->len);
        exit(1);
    }
    if(!null_out && memcmp(buf_cb, buf_ref, sizeof(buf_cb)) != 0)
    {
        fprintf(stderr, "FAIL [%s]: payload or guard mismatch on req=%zu\n", label, req);
        exit(1);
    }
}

static void test_copy_lengths(void)
{
    unsigned char src[600];
    for(size_t i = 0; i < sizeof(src); i++)
        src[i] = (unsigned char)((i * 37u + 11u) & 0xFFu);

    CircularBuffer cb = CircularBufferCreate(256);
    RefQueue rq;
    ref_init(&rq, 256);

    /* Exercise every small-copy length 1..66 plus larger transfers, contiguous and wrapped. */
    size_t extra[] = {96, 128, 255, 256, 300};
    for(size_t n = 1; n <= 66; n++)
    {
        CircularBufferPush(cb, src + n, n);
        ref_push(&rq, src + n, n);
        check_read_or_pop(cb, &rq, n, false, false, "small_read");
        check_read_or_pop(cb, &rq, n, true, false, "small_pop");
    }

    /* Prime non-zero offset so transfers cross the 256-byte boundary. */
    CircularBufferPush(cb, src, 200);
    ref_push(&rq, src, 200);
    check_read_or_pop(cb, &rq, 190, true, false, "prime_wrap");

    for(size_t n = 1; n <= 66; n++)
    {
        CircularBufferPush(cb, src + n, n);
        ref_push(&rq, src + n, n);
        check_read_or_pop(cb, &rq, n, false, false, "wrap_small_read");
        check_read_or_pop(cb, &rq, n, true, false, "wrap_small_pop");
    }

    for(size_t i = 0; i < sizeof(extra) / sizeof(extra[0]); i++)
    {
        size_t n = extra[i];
        CircularBufferPush(cb, src, n);
        ref_push(&rq, src, n);
        check_read_or_pop(cb, &rq, n, false, false, "large_read");
        check_read_or_pop(cb, &rq, n, true, false, "large_pop");
    }

    CircularBufferFree(cb);
    ref_free(&rq);
}

static void test_boundaries_and_fuzz(void)
{
    const size_t caps[] = {1, 2, 3, 7, 8, 15, 16, 63, 64, 257, 1024};
    unsigned char src[1056];
    uint32_t rng = 0x9E3779B9u;

    for(size_t ci = 0; ci < sizeof(caps) / sizeof(caps[0]); ci++)
    {
        size_t cap = caps[ci];
        CircularBuffer cb = CircularBufferCreate(cap);
        RefQueue rq;
        ref_init(&rq, cap);

        if(CircularBufferGetCapacity(cb) != cap || CircularBufferGetSize(cb) != cap ||
           CircularBufferGetDataSize(cb) != 0)
        {
            fprintf(stderr, "FAIL: capacity metadata for cap=%zu\n", cap);
            exit(1);
        }

        for(size_t i = 0; i < sizeof(src); i++)
            src[i] = (unsigned char)((i * 29u + cap) & 0xFFu);

        /* Empty & zero-length checks */
        CircularBufferPush(cb, src, 0);
        check_read_or_pop(cb, &rq, 0, false, false, "empty_zero");
        check_read_or_pop(cb, &rq, 5, false, false, "empty_read");
        check_read_or_pop(cb, &rq, 5, true, false, "empty_pop");
        check_read_or_pop(cb, &rq, 5, true, true, "empty_null_pop");

        /* Exact capacity fill, exact wrap-start push, and overwrite (> capacity) */
        CircularBufferPush(cb, src, cap);
        ref_push(&rq, src, cap);
        check_read_or_pop(cb, &rq, cap, false, false, "full_read");
        CircularBufferPush(cb, src + 3, 1);
        ref_push(&rq, src + 3, 1);
        check_read_or_pop(cb, &rq, cap, false, false, "wrap_overwrite1");
        CircularBufferPush(cb, src + 5, cap + 7);
        ref_push(&rq, src + 5, cap + 7);
        check_read_or_pop(cb, &rq, cap + 2, true, false, "overwrite_pop_all");

        /* Exact end-boundary pop leaving non-empty buffer */
        if(cap >= 4)
        {
            CircularBufferPush(cb, src, cap - 1);
            ref_push(&rq, src, cap - 1);
            check_read_or_pop(cb, &rq, cap - 2, true, false, "shift_head");
            CircularBufferPush(cb, src + 9, cap - 1);
            ref_push(&rq, src + 9, cap - 1);
            check_read_or_pop(cb, &rq, 2, false, false, "exact_end_read");
            check_read_or_pop(cb, &rq, 2, true, false, "exact_end_pop");
            check_read_or_pop(cb, &rq, cap, true, true, "discard_remaining");
        }

        /* Randomized sequence against independent FIFO */
        for(size_t step = 0; step < 400; step++)
        {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            unsigned op = rng % 10;
            size_t len;
            switch((rng >> 4) % 5)
            {
                case 0: len = 0; break;
                case 1: len = 1; break;
                case 2: len = cap; break;
                case 3: len = cap + 1 + (rng % 16); break;
                default: len = 1 + (rng % (cap + 1)); break;
            }
            if(len > sizeof(src))
                len = sizeof(src);

            if(op < 4)
            {
                for(size_t k = 0; k < len; k++)
                    src[k] = (unsigned char)((rng + k * 13u) & 0xFFu);
                CircularBufferPush(cb, src, len);
                ref_push(&rq, src, len);
                if(CircularBufferGetDataSize(cb) != rq.len)
                {
                    fprintf(stderr, "FAIL [fuzz cap=%zu step=%zu]: push dataSize=%zu expected=%zu\n",
                            cap, step, CircularBufferGetDataSize(cb), rq.len);
                    exit(1);
                }
            }
            else if(op < 7)
            {
                check_read_or_pop(cb, &rq, len, true, (op == 6), "fuzz_pop");
            }
            else if(op < 9)
            {
                check_read_or_pop(cb, &rq, len, false, (op == 8), "fuzz_read");
            }
            else
            {
                CircularBufferReset(cb);
                rq.len = 0;
                if(CircularBufferGetDataSize(cb) != 0)
                {
                    fprintf(stderr, "FAIL [fuzz reset cap=%zu]\n", cap);
                    exit(1);
                }
            }
        }

        CircularBufferFree(cb);
        ref_free(&rq);
    }
}

int main(void)
{
    test_copy_lengths();
    test_boundaries_and_fuzz();
    printf("CircularBuffer tests passed\n");
    return 0;
}
