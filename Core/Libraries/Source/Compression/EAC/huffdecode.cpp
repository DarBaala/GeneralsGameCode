/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// Copyright (C) Electronic Arts Canada Inc. 1995-2002.  All rights reserved.

#ifndef __HUFREAD
#define __HUFREAD 1

#include <string.h>
#include "codex.h"
#include "huffcodex.h"

#if defined(_MSC_VER)
#pragma warning(push,1)
#endif

/****************************************************************/
/*  Internal Functions                                          */
/****************************************************************/

struct HuffDecodeContext
{
    unsigned char  *s;
    int             bitsleft;
    unsigned int   bits;
};

/****************************************************************/
/*  Huffman Unpacker                                            */
/****************************************************************/

static int ZERO=0;

#define GET16BITS() \
    bitsunshifted =  qs[0] | (bitsunshifted << 8);\
    bitsunshifted =  qs[1] | (bitsunshifted << 8);\
    qs += 2;


#define SQgetbits(v,n)\
    if (n) \
    { \
        v = bits >> (32-(n));\
        bits <<= (n);\
        bitsleft -= (n);\
    } \
\
    if (bitsleft<0)\
    {\
        GET16BITS() \
\
        bits = bitsunshifted<<(-bitsleft);\
        bitsleft += 16;\
    }


#define SQgetnum(v) \
    if ((int)bits<0)\
    {\
        SQgetbits(v,3);\
        v -= 4;\
    }\
    else\
    {\
        int             n;\
        unsigned int   v1;\
\
        if (bits>>16)\
        {\
            n=2;\
            do\
            {\
                bits <<= 1; \
                ++n;\
            }\
            while ((int)bits>=0);\
            bits <<= 1;\
            bitsleft -= (n-1);\
            SQgetbits(v,ZERO);\
        }\
        else\
        {\
            n=2;\
            do\
            {\
                ++n;\
                SQgetbits(v,1);\
            }\
            while (!v);\
        }\
        if (n>16)\
        {\
            SQgetbits(v,n-16);\
            SQgetbits(v1,16);\
            v = (v1|(v<<16))+(1<<n)-4;\
        }\
        else\
        {\
            SQgetbits(v,n);\
            v = (v+(1<<n)-4);\
        }\
    }

/* note:  requires 'amt' be a multiple of 16 */
#define SQmemset(ptr, val, amt) \
{\
    int i = amt/16;\
    int intval = (val<<24)|(val<<16)|(val<<8)|val;\
    int* lptr = (int*)ptr;\
\
    while (i)\
    {\
        lptr[0] = intval;\
        lptr[1] = intval;\
        lptr[2] = intval;\
        lptr[3] = intval;\
        lptr += 4;\
        --i;\
    }\
}\

static int HUFF_decompress(unsigned char *packbuf, unsigned char *unpackbuf)
{
    unsigned int    type;
    unsigned char   clue;
    int            ulen;
    unsigned int    cmp;
    int             bitnum=0;
    int             cluelen=0;
    unsigned char   *qs;
    unsigned char   *qd;
    unsigned int   bits;
    unsigned int   bitsunshifted=0;
    int             numbits;
    int             bitsleft;
    unsigned int   v;

    qs = packbuf;
    qd = unpackbuf;
    ulen = 0L;

    if (qs)
    {
        {
            int             mostbits;
            int             i;
            int             bitnumtbl[16];
            unsigned int    deltatbl[16];
            unsigned int    cmptbl[16];
            unsigned char   codetbl[256];
            unsigned char   quickcodetbl[256];
            unsigned char   quicklentbl[256];

            bitsleft = -16;                                 /* init bit stream */
            bits = 0;
            SQgetbits(v,ZERO);

            SQgetbits(type,16);

            if (type&0x8000) /* 4 byte size field */
            {
                /* (skip nothing for 0x30fb) */
                if (type&0x100)                                 /* skip ulen */
                {
                    SQgetbits(v,16);
                    SQgetbits(v,16);
                }
                type &= ~0x100;

                SQgetbits(v,16);                                 /* unpack len */
                SQgetbits(ulen,16);
                ulen |= (v<<16);
            }
            else
            {
                /* (skip nothing for 0x30fb) */
                if (type&0x100)                                 /* skip ulen */
                {
                    SQgetbits(v,8);
                    SQgetbits(v,16);
                }
                type &= ~0x100;

                SQgetbits(v,8);                                 /* unpack len */
                SQgetbits(ulen,16);
                ulen |= (v<<16);
            }

            {
                {
                    int numchars;

                    {
                        unsigned int basecmp;

                        {
                            unsigned int t;
                            SQgetbits(t,8);                          /* clue byte */
                            clue = (unsigned char)t;
                        }

                        numchars = 0;
                        numbits = 1;
                        basecmp = (unsigned int) 0;

                        /* decode bitnums */

                        do
                        {
                            basecmp <<= 1;
                            deltatbl[numbits] = basecmp-numchars;

                            SQgetnum(bitnum);               /* # of codes of n bits */
                            bitnumtbl[numbits] = bitnum;

                            numchars += bitnum;
                            basecmp += bitnum;

                            cmp = 0;
                            if (bitnum)                             /* left justify cmp */
                                cmp = (basecmp << (16-numbits) & 0xffff);

                            cmptbl[numbits++] = cmp;

                        }
                        while (!bitnum || cmp);                     /* n+1 bits in cmp? */
                    }
                    cmptbl[numbits-1] = 0xffffffff;               /* force match on most bits */

                    mostbits = numbits-1;

                    /* decode leapfrog code table */

                    {
                        signed char     leap[256];
                        unsigned char   nextchar;

                        SQmemset(leap,0,256);
                        nextchar = (unsigned char) -1;

                        for (i=0;i<numchars;++i)
                        {
                            int leapdelta=0;

                            SQgetnum(leapdelta);
                            ++leapdelta;

                            do
                            {
                                ++nextchar;
                                if (!leap[nextchar])
                                    --leapdelta;
                            } while (leapdelta);

                            leap[nextchar] = 1;
                            codetbl[i] = nextchar;
                        }
                    }
                }

/****************************************************************/
/*  Make fast 8 tables                                          */
/****************************************************************/

                SQmemset(quicklentbl,64,256);

                {
                    int bits;
                    int bitnum;
                    int numbitentries;
                    int nextcode;
                    int nextlen;
                    int i;
                    unsigned char *codeptr;
                    unsigned char *quickcodeptr;
                    unsigned char *quicklenptr;

                    codeptr = codetbl;
                    quickcodeptr = quickcodetbl;
                    quicklenptr = quicklentbl;

                    for (bits=1; bits<=mostbits; ++bits)
                    {
                        bitnum = bitnumtbl[bits];
                        if (bits>=9)
                            break;
                        numbitentries = 1<<(8-bits);

                        while (bitnum--)
                        {
                            nextcode = *codeptr++;
                            nextlen = bits;
                            if (nextcode==clue)
                            {
                                cluelen = bits;
                                nextlen = 96;                   /* will force out of main loop */
                            }
                            for (i=0; i<numbitentries; ++i)
                            {
                                *quickcodeptr++ = (unsigned char) nextcode;
                                *quicklenptr++ = (unsigned char) nextlen;
                            }
                        }
                    }
                }
            }

/****************************************************************/
/*  Main decoder                                                */
/****************************************************************/

            for (;;)
            {
                unsigned char   *quickcodeptr = quickcodetbl;
                unsigned char   *quicklenptr  = quicklentbl;

                goto nextloop;

/* quick 8 fetch */

                do
                {

                    *qd++ = quickcodeptr[bits>>24];
                    GET16BITS();
                    bits = bitsunshifted<<(16-bitsleft);

/* quick 8 decode */

nextloop:
                    numbits = quicklenptr[bits>>24];
                    bitsleft -= numbits;

                    if (bitsleft>=0)
                    {
                        do
                        {
                            *qd++ = quickcodeptr[bits>>24];
                            bits <<= numbits;

                            numbits = quicklenptr[bits>>24];
                            bitsleft -= numbits;
                            if (bitsleft<0) break;
                            *qd++ = quickcodeptr[bits>>24];
                            bits <<= numbits;

                            numbits = quicklenptr[bits>>24];
                            bitsleft -= numbits;
                            if (bitsleft<0) break;
                            *qd++ = quickcodeptr[bits>>24];
                            bits <<= numbits;

                            numbits = quicklenptr[bits>>24];
                            bitsleft -= numbits;
                            if (bitsleft<0) break;
                            *qd++ = quickcodeptr[bits>>24];
                            bits <<= numbits;

                            numbits = quicklenptr[bits>>24];
                            bitsleft -= numbits;

                        } while (bitsleft>=0);
                    }
                    bitsleft += 16;

                } while (bitsleft>=0);  /* would fetching 16 bits do it? */

                bitsleft = bitsleft-16+numbits;   /* back to normal */

/****************************************************************/
/*  16 bit decoder                                              */
/****************************************************************/

                {
                    unsigned char   code;


                    if (numbits!=96)
                    {
                        cmp = (unsigned int) (bits>>16);  /* 16 bit left justified compare */

                        numbits = 8;
                        do
                        {
                            ++numbits;
                        }
                        while (cmp>=cmptbl[numbits]);
                    }
                    else
                        numbits = cluelen;


                    cmp = bits >> (32-(numbits));
                    bits <<= (numbits);
                    bitsleft -= (numbits);

                    code = codetbl[cmp-deltatbl[numbits]];  /* the code */

                    if (code!=clue && bitsleft>=0)
                    {
                        *qd++ = code;
                        goto nextloop;
                    }

                    if (bitsleft<0)
                    {
                        GET16BITS();
                        bits = bitsunshifted<<-bitsleft;
                        bitsleft += 16;
                    }

                    if (code!=clue)
                    {
                        *qd++ = code;
                        goto nextloop;
                    }

                    /* handle clue */

                    {
                        int    runlen=0;
                        unsigned char *d=qd;
                        unsigned char *dest;

                        SQgetnum(runlen);
                        if (runlen)                             /* runlength sequence */
                        {
                            dest = d+runlen;
                            code = *(d-1);
                            do
                            {
                                *d++ = code;
                            } while (d<dest);

                            qd = d;
                            goto nextloop;
                        }
                    }

                    SQgetbits(v,1);                         /* End Of File */
                    if (v)
                        break;

                    {
                        unsigned int t;
                        SQgetbits(t,8);                    /* explicite byte */
                        code = (unsigned char)t;
                    }
                    *qd++ = code;
                    goto nextloop;
                }

            }


/****************************************************************/
/*  Undelta                                                     */
/****************************************************************/

            {
                int i;
                int nextchar;

                if (type==0x32fb || type==0xb2fb)                           /* deltaed? */
                {
                    i = 0;
                    qd = unpackbuf;
                    while (qd<unpackbuf+ulen)
                    {
                        i += (int) *qd;
                        *qd++ = (unsigned char) i;
                    }
                }
                else if (type==0x34fb || type==0xb4fb)                      /* accelerated? */
                {

                    i = 0;
                    nextchar = 0;
                    qd = unpackbuf;
                    while (qd<unpackbuf+ulen)
                    {
                        i += (int) *qd;
                        nextchar += i;
                        *qd++ = (unsigned char) nextchar;
                    }
                }
            }
        }
    }
    return(ulen);
}

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

/****************************************************************/
/*  Information Functions                                       */
/****************************************************************/

/* check for reasonable header: */
/* 30fb..35fb header */

bool GCALL HUFF_is(const void *compresseddata)
{
    bool ok=false;
    int packtype=ggetm(compresseddata,2);

    if (packtype==0x30fb ||
     packtype==0x31fb ||
     packtype==0x32fb ||
     packtype==0x33fb ||
     packtype==0x34fb ||
     packtype==0x35fb ||
     packtype==0xb0fb ||
     packtype==0xb1fb ||
     packtype==0xb2fb ||
     packtype==0xb3fb ||
     packtype==0xb4fb ||
     packtype==0xb5fb)
        ok = true;

    return(ok);
}


/****************************************************************/
/*  Decode Functions                                            */
/****************************************************************/

int GCALL HUFF_size(const void *compresseddata)
{
    int len=0;
    int packtype=ggetm(compresseddata,2);
    int ssize=(packtype&0x8000)?4:3;

    if (packtype&0x100)     /* 31fb 33fb 35fb */
    {
        len = ggetm((char *)compresseddata+2+ssize,ssize);
    }
    else                    /* 30fb 32fb 34fb */
    {
        len = ggetm((char *)compresseddata+2,ssize);
    }

    return(len);
}

int GCALL HUFF_decode(void *dest, const void *compresseddata, int *compressedsize)
{
    return(HUFF_decompress((unsigned char *)compresseddata, (unsigned char *)dest));
}

/* TheSuperHackers @security DarBaala 26/12/2026 HUFF_decode trusts the data: a broken or crafted stream reads and writes outside
   the buffers and its tables, and a bad code table loops without end. This one decodes the same stream with a plain bit reader:
   every read stays inside the compressed data, every write inside the unpacked size from the header, which must fit into
   destsize and must come out exactly, and the code tables are checked before use. */

struct HuffBoundedReader
{
    const unsigned char *s;
    unsigned int  size;
    unsigned int  pos;                          /* in bits */
    int           ok;
};

static unsigned int HUFF_bounded_bits(struct HuffBoundedReader *r, unsigned int n)
{
    unsigned int v = 0;
    unsigned int i;

    if (n == 0)
        return 0;
    if (!r->ok || n > 32 || (r->size*8u - r->pos) < n)
    {
        r->ok = 0;
        return 0;
    }
    for (i = 0; i < n; ++i)
    {
        v = (v<<1) | ((r->s[r->pos>>3] >> (7 - (r->pos&7))) & 1);
        ++r->pos;
    }
    return v;
}

/* the number format of HUFF_decode (SQgetnum), also its form for 16 or more leading zeros */
static unsigned int HUFF_bounded_num(struct HuffBoundedReader *r)
{
    unsigned int zeros = 0;
    unsigned int n;
    unsigned int v;

    if (HUFF_bounded_bits(r, 1))
        return HUFF_bounded_bits(r, 2);         /* 1xx: 4..7 minus 4 */
    if (!r->ok)
        return 0;
    zeros = 1;
    while (!HUFF_bounded_bits(r, 1))
    {
        if (!r->ok || ++zeros > 24)
        {
            r->ok = 0;
            return 0;
        }
    }
    n = (zeros < 16) ? zeros + 2 : zeros + 3;
    v = HUFF_bounded_bits(r, n);
    return v + (1u<<n) - 4;
}

int GCALL HUFF_decode_bounded(void *dest, int destsize, const void *compresseddata, int compressedsize)
{
    struct HuffBoundedReader r;
    unsigned char *dstart;
    unsigned char *d;
    unsigned char *dend;
    unsigned int  type;
    unsigned int  ulen;
    unsigned int  clue;
    unsigned int  v;
    unsigned int  numbits;
    unsigned int  mostbits;
    unsigned int  numchars;
    unsigned int  basecmp;
    unsigned int  bitnum;
    unsigned int  cmp;
    unsigned int  first[17];                    /* first code of each length */
    unsigned int  count[17];                    /* number of codes of each length */
    unsigned int  offset[17];                   /* index in codetbl of the first code of each length */
    unsigned char codetbl[256];
    unsigned int  i;

    if (dest == 0 || compresseddata == 0 || destsize <= 0 || compressedsize < 2)
        return 0;

    r.s = (const unsigned char *) compresseddata;
    r.size = (unsigned int) compressedsize;
    r.pos = 0;
    r.ok = 1;
    dstart = (unsigned char *) dest;

    type = HUFF_bounded_bits(&r, 16);
    if (type&0x8000)                            /* 4 byte size field */
    {
        if (type&0x100)                         /* skip ulen */
            HUFF_bounded_bits(&r, 32);
        ulen = HUFF_bounded_bits(&r, 32);
    }
    else
    {
        if (type&0x100)                         /* skip ulen */
            HUFF_bounded_bits(&r, 24);
        ulen = HUFF_bounded_bits(&r, 24);
    }
    type &= ~0x100;
    if (!r.ok || ulen == 0 || ulen > (unsigned int) destsize)
        return 0;
    dend = dstart + ulen;

    clue = HUFF_bounded_bits(&r, 8);

    /* number of codes of each length, until the code is complete */
    numchars = 0;
    numbits = 1;
    basecmp = 0;
    do
    {
        if (numbits > 16)
            return 0;
        basecmp <<= 1;
        bitnum = HUFF_bounded_num(&r);
        if (!r.ok || bitnum > 256 - numchars)
            return 0;
        first[numbits] = basecmp;
        count[numbits] = bitnum;
        offset[numbits] = numchars;
        numchars += bitnum;
        basecmp += bitnum;
        cmp = 0;
        if (bitnum)
            cmp = (basecmp << (16-numbits)) & 0xffff;
        ++numbits;
    }
    while (!bitnum || cmp);
    mostbits = numbits-1;
    if (basecmp != (1u<<mostbits))              /* too many codes for the lengths */
        return 0;

    /* leapfrog code table */
    {
        unsigned char leap[256];
        unsigned int  nextchar = 255;

        memset(leap, 0, sizeof(leap));
        for (i=0;i<numchars;++i)
        {
            unsigned int leapdelta = HUFF_bounded_num(&r);
            if (!r.ok || leapdelta > 255)
                return 0;
            ++leapdelta;
            do
            {
                nextchar = (nextchar+1)&255;
                if (!leap[nextchar])
                    --leapdelta;
            } while (leapdelta);
            leap[nextchar] = 1;
            codetbl[i] = (unsigned char) nextchar;
        }
    }

    /* codes */
    d = dstart;
    for (;;)
    {
        unsigned int code = 0;
        unsigned int len;
        unsigned int symbol = 256;

        for (len = 1; len <= mostbits; ++len)
        {
            code = (code<<1) | HUFF_bounded_bits(&r, 1);
            if (!r.ok)
                return 0;
            if (code - first[len] < count[len])
            {
                symbol = codetbl[offset[len] + code - first[len]];
                break;
            }
        }
        if (symbol == 256)
            return 0;

        if (symbol != clue)
        {
            if (d >= dend)
                return 0;
            *d++ = (unsigned char) symbol;
            continue;
        }

        /* clue: a run of the last byte, the end, or an explicit byte */
        v = HUFF_bounded_num(&r);
        if (!r.ok)
            return 0;
        if (v)
        {
            if (d == dstart || v > (unsigned int)(dend-d))
                return 0;
            memset(d, *(d-1), v);
            d += v;
            continue;
        }
        if (HUFF_bounded_bits(&r, 1))           /* End Of File */
            break;
        v = HUFF_bounded_bits(&r, 8);           /* explicit byte */
        if (!r.ok || d >= dend)
            return 0;
        *d++ = (unsigned char) v;
    }
    if (!r.ok || d != dend)
        return 0;

    /* undelta */
    if (type==0x32fb || type==0xb2fb)           /* deltaed? */
    {
        unsigned int sum = 0;
        for (d = dstart; d < dend; ++d)
        {
            sum += *d;
            *d = (unsigned char) sum;
        }
    }
    else if (type==0x34fb || type==0xb4fb)      /* accelerated? */
    {
        unsigned int sum = 0;
        unsigned int nextchar = 0;
        for (d = dstart; d < dend; ++d)
        {
            sum += *d;
            nextchar += sum;
            *d = (unsigned char) nextchar;
        }
    }
    return (int) ulen;
}

#endif

