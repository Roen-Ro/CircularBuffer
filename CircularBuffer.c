//
//  CircularBuffer.c
//
//  Created by 罗亮富(Roen zxllf23@163.com) on 14-1-14.
//  Copyright (c) 2014年 All rights reserved.
//


#include "CircularBuffer.h"
#include <string.h>

struct s_circularBuffer{

    size_t size;        // capacity bytes size
    size_t dataSize;    // occupied data size
    size_t headOffset;  // oldest byte position offset in [0, size), 0 when empty
    size_t writeOffset; // next write position offset in [0, size), 0 when empty
    unsigned char buffer[];

};

static inline void cb_copy_small(unsigned char *dst, const unsigned char *src, size_t n)
{
    if(n >= 32)
    {
        memcpy(dst, src, 32);
        memcpy(dst + n - 32, src + n - 32, 32);
    }
    else if(n >= 16)
    {
        memcpy(dst, src, 16);
        memcpy(dst + n - 16, src + n - 16, 16);
    }
    else if(n >= 8)
    {
        memcpy(dst, src, 8);
        memcpy(dst + n - 8, src + n - 8, 8);
    }
    else if(n >= 4)
    {
        memcpy(dst, src, 4);
        memcpy(dst + n - 4, src + n - 4, 4);
    }
    else if(n >= 2)
    {
        memcpy(dst, src, 2);
        dst[n - 1] = src[n - 1];
    }
    else if(n == 1)
    {
        dst[0] = src[0];
    }
}

extern CircularBuffer CircularBufferCreate(size_t size)
{
    size_t totalSize = sizeof(struct s_circularBuffer) + size;
    CircularBuffer buffer = (CircularBuffer)malloc(totalSize);
    buffer->size = size;
    CircularBufferReset(buffer);
    return buffer;
}

void CircularBufferFree(CircularBuffer cBuf)
{
    CircularBufferReset(cBuf);
    cBuf->size = 0;
    free(cBuf);
}

void CircularBufferReset(CircularBuffer cBuf)
{
    cBuf->headOffset = 0;
    cBuf->writeOffset = 0;
    cBuf->dataSize = 0;
}

size_t CircularBufferGetCapacity(CircularBuffer cBuf)
{
    return cBuf->size;
}

size_t CircularBufferGetSize(CircularBuffer cBuf)
{
    return cBuf->size;
}

size_t CircularBufferGetDataSize(CircularBuffer cBuf)
{
    return cBuf->dataSize;
}

void CircularBufferPush(CircularBuffer cBuf, void *src, size_t length)
{
    size_t size = cBuf->size;
    if(length == 0 || size == 0)
        return;

    const unsigned char *pSrc = (const unsigned char *)src;
    size_t writableLen = length;

    if(writableLen > size)//in case of size overflow
    {
        pSrc += writableLen - size;
        writableLen = size;
    }

    size_t dataSize = cBuf->dataSize;
    size_t writePos = cBuf->writeOffset;
    size_t first = size - writePos;
    size_t nextWrite = (writableLen < first) ? (writePos + writableLen) : (writableLen - first);
    cBuf->writeOffset = nextWrite;

    if(writableLen > size - dataSize)
    {
        cBuf->headOffset = nextWrite;
        cBuf->dataSize = size;
    }
    else
    {
        cBuf->dataSize = dataSize + writableLen;
    }

    if(writableLen <= first)
    {
        if(writableLen <= 64)
            cb_copy_small(cBuf->buffer + writePos, pSrc, writableLen);
        else
            memcpy(cBuf->buffer + writePos, pSrc, writableLen);
    }
    else
    {
        memcpy(cBuf->buffer + writePos, pSrc, first);
        memcpy(cBuf->buffer, pSrc + first, writableLen - first);
    }
}

static inline size_t inter_circularBuffer_read(CircularBuffer cBuf, size_t length, void *dataOut, bool resetHead)
{
    size_t dataSize = cBuf->dataSize;
    if(dataSize == 0 || length == 0)
        return 0;

    size_t rdLen = (length < dataSize) ? length : dataSize;
    size_t size = cBuf->size;
    size_t head = cBuf->headOffset;
    size_t first = size - head;

    if(resetHead)
    {
        size_t rem = dataSize - rdLen;
        cBuf->dataSize = rem;
        if(rem == 0)
        {
            cBuf->headOffset = 0;
            cBuf->writeOffset = 0;
        }
        else
        {
            cBuf->headOffset = (rdLen < first) ? (head + rdLen) : (rdLen - first);
        }
    }

    if(dataOut)
    {
        unsigned char *dst = (unsigned char *)dataOut;
        if(rdLen <= first)
        {
            if(rdLen <= 64)
                cb_copy_small(dst, cBuf->buffer + head, rdLen);
            else
                memcpy(dst, cBuf->buffer + head, rdLen);
        }
        else
        {
            memcpy(dst, cBuf->buffer + head, first);
            memcpy(dst + first, cBuf->buffer, rdLen - first);
        }
    }

    return rdLen;
}


size_t CircularBufferPop(CircularBuffer cBuf, size_t length, void *dataOut)
{
    return inter_circularBuffer_read(cBuf, length, dataOut, true);
}

size_t CircularBufferRead(CircularBuffer cBuf, size_t length, void *dataOut)
{
    return inter_circularBuffer_read(cBuf, length, dataOut, false);
}


//print circular buffer's content into str,
void CircularBufferPrint(CircularBuffer cBuf, bool hex)
{
    char *b = (char *)cBuf->buffer;
    size_t cSize = CircularBufferGetSize(cBuf);
    size_t dataSize = CircularBufferGetDataSize(cBuf);
    size_t head = cBuf->headOffset;
    char *str = malloc(2*cSize+1);

    char c;

    for(size_t i=0; i<cSize; i++)
    {
        if(dataSize == 0)
        {
            c = '_';
        }
        else if(head + dataSize <= cSize)
        {
            if(i >= head && i < head + dataSize)
                c = b[i];
            else
                c = '_';
        }
        else
        {
            size_t end = head + dataSize - cSize;
            if(i >= head || i < end)
                c = b[i];
            else
                c = '_';
        }
        if(hex)
            sprintf(str+i*2, "%02X|",c);
        else
            sprintf(str+i*2, "%c|",c);
    }

    printf("CircularBuffer: %s <size %zu dataSize:%zu>\n",str,CircularBufferGetSize(cBuf),CircularBufferGetDataSize(cBuf));

    free(str);
}
