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

#ifndef __BTRREAD
#define __BTRREAD 1

#include <string.h>
#include "codex.h"
#include "btreecodex.h"

/****************************************************************/
/*  Internal Functions                                          */
/****************************************************************/

struct BTreeDecodeContext
{
    signed char    cluetbl[256];
    unsigned char  left[256];
    unsigned char  right[256];
    unsigned char  *d;
};

static void BTREE_chase(struct BTreeDecodeContext *DC, unsigned char node)
{
    if (DC->cluetbl[node])
    {
        BTREE_chase(DC,DC->left[node]);
        BTREE_chase(DC,DC->right[node]);
        return;
    }
    *DC->d++ = node;
}

static int BTREE_decompress(unsigned char *packbuf,unsigned char *unpackbuf)
{
    int  node;
    int  i;
    int  nodes;
    int  clue;
    int ulen;
    unsigned char *s;
    signed char c;
    unsigned int type;
    struct BTreeDecodeContext DC;

    s = packbuf;
    DC.d = unpackbuf;
    ulen = 0L;

    if (s)
    {
        type = ggetm(s,2);
        s += 2;

        /* (skip nothing for 0x46fb) */
        if (type==0x47fb)                       /* skip ulen */
            s += 3;

        ulen = ggetm(s,3);
        s += 3;

        for (i=0;i<256;++i)                     /* 0 means a code is a leaf */
            DC.cluetbl[i] = 0;

        clue = *s++;
        DC.cluetbl[clue] = 1;                   /* mark clue as special */

        nodes = *s++;
        for (i=0;i<nodes;++i)
        {   node = *s++;
            DC.left[node]  = *s++;
            DC.right[node] = *s++;
            DC.cluetbl[node] = (signed char)-1;
        }

        for (;;)
        {
            node = (int) *s++;
            c=DC.cluetbl[node];
            if (!c)
            {
                *DC.d++ = (unsigned char) node;
                continue;
            }
            if (c<0)
            {
                BTREE_chase(&DC,DC.left[node]);
                BTREE_chase(&DC,DC.right[node]);
                continue;
            }
            node = (int) *s++;
            if (node)
            {
                *DC.d++ = (char) node;
                continue;
            }
            break;
        }
    }
    return(ulen);
}

/****************************************************************/
/*  Information Functions                                       */
/****************************************************************/

/* check for reasonable header: */
/* 46fb header */

bool GCALL BTREE_is(const void *compresseddata)
{
    bool ok=false;

    if (ggetm(compresseddata,2)==0x46fb ||
     ggetm(compresseddata,2)==0x47fb)
        ok = true;

    return(ok);
}


/****************************************************************/
/*  Decode Functions                                            */
/****************************************************************/

int GCALL BTREE_size(const void *compresseddata)
{
    int len=0;

    if (ggetm(compresseddata,2)==0x46fb)
    {
        len = ggetm((char *)compresseddata+2,3);
    }
    else
    {
        len = ggetm((char *)compresseddata+2+3,3);
    }

    return(len);
}

int GCALL BTREE_decode(void *dest, const void *compresseddata, int *compressedsize)
{
    return(BTREE_decompress((unsigned char *)compresseddata,(unsigned char *)dest));
}

/* TheSuperHackers @security DarBaala 26/12/2026 BTREE_decode trusts the data: a broken or crafted stream reads and writes outside
   the buffers, and a node that contains itself recurses without end. This one decodes the same stream, but every read stays
   inside the compressed data and every write inside the unpacked size from the header, which must fit into destsize and must
   come out exactly. A node whose expansion contains itself, or a node that uses the clue as a part, is refused. */

#define BTREE_LEN_UNKNOWN 0u
#define BTREE_LEN_BUSY    0xffffffffu

struct BTreeBoundedContext
{
    signed char    cluetbl[256];
    unsigned char  left[256];
    unsigned char  right[256];
    unsigned int   len[256];                    /* bytes a node expands to, capped at limit+1 */
    unsigned int   limit;
    unsigned char  *d;
};

/* length of the expansion of a node, 0 if it contains itself or the clue */
static unsigned int BTREE_bounded_length(struct BTreeBoundedContext *DC, unsigned char node)
{
    unsigned int l;
    unsigned int r;
    unsigned int sum;

    if (DC->cluetbl[node] == 0)
        return 1;
    if (DC->cluetbl[node] > 0)                  /* the clue has no parts */
        return 0;
    if (DC->len[node] == BTREE_LEN_BUSY)        /* contains itself */
        return 0;
    if (DC->len[node] != BTREE_LEN_UNKNOWN)
        return DC->len[node];

    DC->len[node] = BTREE_LEN_BUSY;
    l = BTREE_bounded_length(DC, DC->left[node]);
    r = (l != 0) ? BTREE_bounded_length(DC, DC->right[node]) : 0;
    if (l == 0 || r == 0)
        return 0;                               /* stays busy: refused again at once */
    sum = l + r;
    if (sum > DC->limit + 1 || sum < l)
        sum = DC->limit + 1;
    DC->len[node] = sum;
    return sum;
}

/* only called for nodes whose length was checked: no cycles, depth at most 256 */
static void BTREE_bounded_chase(struct BTreeBoundedContext *DC, unsigned char node)
{
    if (DC->cluetbl[node])
    {
        BTREE_bounded_chase(DC, DC->left[node]);
        BTREE_bounded_chase(DC, DC->right[node]);
        return;
    }
    *DC->d++ = node;
}

int GCALL BTREE_decode_bounded(void *dest, int destsize, const void *compresseddata, int compressedsize)
{
    const unsigned char *s;
    const unsigned char *send;
    unsigned char *dstart;
    unsigned char *dend;
    unsigned int type;
    unsigned int ulen;
    unsigned int nodes;
    unsigned int clue;
    unsigned int node;
    unsigned int i;
    struct BTreeBoundedContext DC;

    if (dest == 0 || compresseddata == 0 || destsize <= 0 || compressedsize < 2)
        return 0;

    s = (const unsigned char *) compresseddata;
    send = s + compressedsize;
    dstart = (unsigned char *) dest;

    type = (s[0]<<8) + s[1];
    s += 2;
    if (send-s < ((type==0x47fb) ? 6 : 3))
        return 0;
    if (type==0x47fb)                           /* skip ulen */
        s += 3;
    ulen = (s[0]<<16) + (s[1]<<8) + s[2];
    s += 3;
    if (ulen == 0 || ulen > (unsigned int) destsize)
        return 0;
    dend = dstart + ulen;

    for (i=0;i<256;++i)                         /* 0 means a code is a leaf */
    {
        DC.cluetbl[i] = 0;
        DC.left[i] = 0;
        DC.right[i] = 0;
        DC.len[i] = BTREE_LEN_UNKNOWN;
    }
    DC.limit = ulen;
    DC.d = dstart;

    if (send-s < 2)
        return 0;
    clue = *s++;
    DC.cluetbl[clue] = 1;                       /* mark clue as special */
    nodes = *s++;
    if ((unsigned int)(send-s) < nodes*3)
        return 0;
    for (i=0;i<nodes;++i)
    {
        node = *s++;
        DC.left[node]  = *s++;
        DC.right[node] = *s++;
        DC.cluetbl[node] = (signed char)-1;
    }

    for (;;)
    {
        signed char c;

        if (s >= send)
            return 0;
        node = *s++;
        c = DC.cluetbl[node];
        if (!c)
        {
            if (DC.d >= dend)
                return 0;
            *DC.d++ = (unsigned char) node;
            continue;
        }
        if (c<0)
        {
            const unsigned int length = BTREE_bounded_length(&DC, (unsigned char) node);
            if (length == 0 || length > (unsigned int)(dend-DC.d))
                return 0;
            BTREE_bounded_chase(&DC, DC.left[node]);
            BTREE_bounded_chase(&DC, DC.right[node]);
            continue;
        }
        if (s >= send)
            return 0;
        node = *s++;
        if (node)
        {
            if (DC.d >= dend)
                return 0;
            *DC.d++ = (unsigned char) node;
            continue;
        }
        break;
    }

    if (DC.d != dend)
        return 0;
    return (int) ulen;
}

#endif

