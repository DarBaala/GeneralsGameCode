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

#ifndef __REFREAD
#define __REFREAD 1

#include <string.h>
#include "codex.h"
#include "refcodex.h"

/****************************************************************/
/*  Information Functions                                       */
/****************************************************************/

/* check for reasonable header: */
/* 10fb header */

bool GCALL REF_is(const void *compresseddata)
{
    bool ok=false;
    int packtype=ggetm(compresseddata,2);

    if (packtype==0x10fb ||
     packtype==0x11fb ||
     packtype==0x90fb ||
     packtype==0x91fb)
        ok = true;

    return(ok);
}


/****************************************************************/
/*  Decode Functions                                            */
/****************************************************************/

int GCALL REF_size(const void *compresseddata)
{
    int len=0;
    int packtype=ggetm(compresseddata,2);
    int ssize=(packtype&0x8000)?4:3;

    if (packtype&0x100)     /* 11fb */
    {
        len = ggetm((char *)compresseddata+2+ssize,ssize);
    }
    else                    /* 10fb */
    {
        len = ggetm((char *)compresseddata+2,ssize);
    }

    return(len);
}


int GCALL REF_decode(void *dest, const void *compresseddata, int *compressedsize)
{
    unsigned char *s;
    unsigned char *ref;
    unsigned char *d;
    unsigned char first;
    unsigned char second;
    unsigned char third;
    unsigned char forth;
    unsigned int  run;
    unsigned int  type;
    int          ulen;

    s = (unsigned char *) compresseddata;
    d = (unsigned char *) dest;
    ulen = 0L;

    if (s)
    {
        type = *s++;
        type = (type<<8) + *s++;

        if (type&0x8000) /* 4 byte size field */
        {
            if (type&0x100)                       /* skip ulen */
                s += 4;

            ulen = *s++;
            ulen = (ulen<<8) + *s++;
            ulen = (ulen<<8) + *s++;
            ulen = (ulen<<8) + *s++;
        }
        else
        {
            if (type&0x100)                       /* skip ulen */
                s += 3;

            ulen = *s++;
            ulen = (ulen<<8) + *s++;
            ulen = (ulen<<8) + *s++;
        }

        for (;;)
        {
            first = *s++;
            if (!(first&0x80))          /* short form */
            {
                second = *s++;
                run = first&3;
                while (run--)
                    *d++ = *s++;
                ref = d-1 - (((first&0x60)<<3) + second);
                run = ((first&0x1c)>>2)+3-1;
                do
                {
                    *d++ = *ref++;
                } while (run--);
                continue;
            }
            if (!(first&0x40))          /* int form */
            {
                second = *s++;
                third = *s++;
                run = second>>6;
                while (run--)
                    *d++ = *s++;

                ref = d-1 - (((second&0x3f)<<8) + third);

                run = (first&0x3f)+4-1;
                do
                {
                    *d++ = *ref++;
                } while (run--);
                continue;
            }
            if (!(first&0x20))          /* very int form */
            {
                second = *s++;
                third = *s++;
                forth = *s++;
                run = first&3;
                while (run--)
                    *d++ = *s++;

                ref = d-1 - (((first&0x10)>>4<<16) +  (second<<8) + third);

                run = ((first&0x0c)>>2<<8) + forth + 5-1;
                do
                {
                    *d++ = *ref++;
                } while (run--);
                continue;
            }
            run = ((first&0x1f)<<2)+4;  /* literal */
            if (run<=112)
            {
                while (run--)
                    *d++ = *s++;
                continue;
            }
            run = first&3;              /* eof (+0..3 literal) */
            while (run--)
                *d++ = *s++;
            break;
        }
    }
    if (compressedsize)
        *compressedsize = (int)((char *)s-(char *)compresseddata);
    return(ulen);
}


/* TheSuperHackers @security DarBaala 25/12/2026 REF_decode trusts the data: a broken or crafted stream reads and writes outside
   the buffers. This one decodes the same stream, but every read stays inside the compressed data and every write and back
   reference inside the unpacked size from the header, which must fit into destsize and must come out exactly. */
int GCALL REF_decode_bounded(void *dest, int destsize, const void *compresseddata, int compressedsize)
{
    const unsigned char *s;
    const unsigned char *send;
    unsigned char *d;
    unsigned char *dstart;
    unsigned char *dend;
    unsigned int  type;
    unsigned int  first;
    unsigned int  second;
    unsigned int  third;
    unsigned int  forth;
    unsigned int  run;
    unsigned int  copy;
    unsigned int  offset;
    unsigned int  ulen;
    int           ssize;
    int           i;

    if (dest == 0 || compresseddata == 0 || destsize <= 0 || compressedsize < 2)
        return 0;

    s = (const unsigned char *) compresseddata;
    send = s + compressedsize;
    dstart = (unsigned char *) dest;
    d = dstart;

    type = *s++;
    type = (type<<8) + *s++;
    ssize = (type&0x8000) ? 4 : 3;
    if (send-s < ((type&0x100) ? 2*ssize : ssize))
        return 0;
    if (type&0x100)                             /* skip ulen */
        s += ssize;
    ulen = 0;
    for (i = 0; i < ssize; ++i)
        ulen = (ulen<<8) + *s++;
    if (ulen == 0 || ulen > (unsigned int) destsize)
        return 0;
    dend = dstart + ulen;

    for (;;)
    {
        if (s >= send)
            return 0;
        first = *s++;
        if (!(first&0x80))                      /* short form */
        {
            if (send-s < 1)
                return 0;
            second = *s++;
            run = first&3;
            offset = ((first&0x60)<<3) + second + 1;
            copy = ((first&0x1c)>>2) + 3;
        }
        else if (!(first&0x40))                 /* int form */
        {
            if (send-s < 2)
                return 0;
            second = *s++;
            third = *s++;
            run = second>>6;
            offset = ((second&0x3f)<<8) + third + 1;
            copy = (first&0x3f) + 4;
        }
        else if (!(first&0x20))                 /* very int form */
        {
            if (send-s < 3)
                return 0;
            second = *s++;
            third = *s++;
            forth = *s++;
            run = first&3;
            offset = ((first&0x10)>>4<<16) + (second<<8) + third + 1;
            copy = ((first&0x0c)>>2<<8) + forth + 5;
        }
        else
        {
            run = ((first&0x1f)<<2)+4;          /* literal */
            if (run > 112)
                run = first&3;                  /* eof (+0..3 literal) */
            if ((unsigned int)(send-s) < run || (unsigned int)(dend-d) < run)
                return 0;
            memcpy(d, s, run);
            d += run;
            s += run;
            if (first > 0xfb)                   /* that was the eof */
                break;
            continue;
        }

        if ((unsigned int)(send-s) < run || (unsigned int)(dend-d) < run)
            return 0;
        memcpy(d, s, run);
        d += run;
        s += run;

        if (offset > (unsigned int)(d-dstart) || (unsigned int)(dend-d) < copy)
            return 0;
        {
            const unsigned char *ref = d - offset;
            while (copy--)                      /* may overlap: byte by byte, as in REF_decode */
                *d++ = *ref++;
        }
    }

    if (d != dend)
        return 0;
    return (int) ulen;
}

#endif

