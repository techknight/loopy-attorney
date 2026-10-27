// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Raw DEFLATE decoder (aa_inflate.h), written from RFC 1951.
//
// Speed matters more than size here: on the console every scene change waits
// for this. So symbols are decoded through a lookup table indexed by the
// next bits of the stream (9 for literals and lengths, 6 for distances),
// which resolves almost every code in one step; longer codes fall back to
// the canonical walk, a bit at a time. The decoding loops run from work RAM
// on the console (AA_RAMFUNC), where an instruction fetch costs a third of
// what it does from the cartridge.
//

#include "aa_inflate.h"

// src/ stays free of the platform's headers, so the work-RAM placement is
// spelled out here; the linker script collects .ramfunc and the start-up
// code copies it up. The host build has no such thing.
#ifdef CASIO_LOOPY
#define AA_RAMFUNC __attribute__((section(".ramfunc"), noinline))
// The small tables the inner loop reads on every match, and the distance
// code's look-up table. As const data they would sit in the cartridge,
// where each read waits on the bus; in work RAM (where they were until
// 2026-10-26) each read moved its open row away from the loop's own code
// and the next fetch moved it back. In the CPU's on-chip RAM neither
// happens (docs/perf.md). Dropping const is not enough to keep them out of
// the cartridge (the compiler sees nothing writes them and makes them
// read-only again), so they are put in a section by name; the linker
// script gathers .onchip.* and the start-up code copies it up. About 330
// bytes. Nothing writes the constant ones.
#define AA_HOT_TABLE static __attribute__((section(".onchip.aa_inflate")))
#define AA_HOT_VAR   static __attribute__((section(".onchip.aa_inflate_var")))
#else
#define AA_RAMFUNC
#define AA_HOT_TABLE static const
#define AA_HOT_VAR   static
#endif

// Two ways of writing the inner loop. Variant 1 shifts the bit buffer with
// C's shift operators, which on the SH-1 -- it has no barrel shifter -- are
// calls to libgcc. Variant 2 shifts through a switch over constant amounts,
// which the compiler does with the CPU's own 1-, 2-, 8- and 16-place shifts,
// and takes the low-bit masks from a table. Measured on a console, one
// 49,664-byte picture: 380 ms against 283 ms, so variant 2 is the default
// (LoopyMSE had them only 10 % apart). The tests and the timing ROM build
// this file a second time, under another name, to keep the other variant
// honest (host/inflate_alt.c, platform/lp_bench_alt.c).
#ifndef AA_INFLATE_FN
#define AA_INFLATE_FN aa_inflate
#endif
#ifndef AA_INFLATE_VARIANT
#define AA_INFLATE_VARIANT 2
#endif

#define MAXBITS   15
#define MAXLCODES 286
#define MAXDCODES 30
#define FIXLCODES 288
#define FASTL     9
#define FASTD     6

// A look-up entry: (length << 12) | symbol for a code of at most `fastbits`
// bits. A code longer than that has LONG | its first `fastbits` bits (as a
// number, first bit highest) at the index those bits make, so the walk can
// carry on from there (WalkLong); 0 is no code at all.
#define LONG 0x0800u

typedef struct {
	uint16_t count[MAXBITS + 1];    // codes of each length
	uint16_t symbol[FIXLCODES];     // symbols in canonical order
	uint16_t *fast;                 // as above: 1 << fastbits entries
	uint16_t long_first;            // the canonical walk's first and index
	uint16_t long_index;            // as it reaches length fastbits + 1
	uint8_t fastbits;
} huff_t;

typedef struct {
	const uint8_t *in;
	const uint8_t *in_end;
	uint32_t bits;                  // the stream's next bits, LSB first
	unsigned nbits;
	unsigned pad;                   // zero bytes supplied past the input's end
} bits_t;

static huff_t lencode, distcode;
// Their look-up tables, apart, so the small one can go where the hot
// tables go; the literal and length code's is too big for there (1 KB).
static uint16_t len_fast[1 << FASTL];
AA_HOT_VAR uint16_t dist_fast[1 << FASTD];

// Base values and extra bits of the length and distance symbols (RFC 1951,
// 3.2.5).
AA_HOT_TABLE uint16_t len_base[29] = {
	3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
	67, 83, 99, 115, 131, 163, 195, 227, 258
};
AA_HOT_TABLE uint8_t len_extra[29] = {
	0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4,
	5, 5, 5, 5, 0
};
AA_HOT_TABLE uint16_t dist_base[30] = {
	1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513,
	769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
};
AA_HOT_TABLE uint8_t dist_extra[30] = {
	0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10,
	11, 11, 12, 12, 13, 13
};

#if AA_INFLATE_VARIANT == 2
AA_HOT_TABLE uint16_t low_mask[14] = {
	0x0000, 0x0001, 0x0003, 0x0007, 0x000F, 0x001F, 0x003F, 0x007F, 0x00FF,
	0x01FF, 0x03FF, 0x07FF, 0x0FFF, 0x1FFF
};

// No amount past the cases ever comes: a code is at most 15 bits (MAXBITS,
// and Build takes no longer length), extra bits at most 13, and FILL
// shifts only while it holds fewer than 15. Saying so lets gcc drop the
// range check in front of each jump table, two instructions a shift.
static inline uint32_t Shr(uint32_t v, unsigned n)
{
	switch (n) {
	case 0: return v;
	case 1: return v >> 1;
	case 2: return v >> 2;
	case 3: return v >> 3;
	case 4: return v >> 4;
	case 5: return v >> 5;
	case 6: return v >> 6;
	case 7: return v >> 7;
	case 8: return v >> 8;
	case 9: return v >> 9;
	case 10: return v >> 10;
	case 11: return v >> 11;
	case 12: return v >> 12;
	case 13: return v >> 13;
	case 14: return v >> 14;
	case 15: return v >> 15;
	default: __builtin_unreachable();
	}
}

static inline uint32_t Shl(uint32_t v, unsigned n)
{
	switch (n) {
	case 0: return v;
	case 1: return v << 1;
	case 2: return v << 2;
	case 3: return v << 3;
	case 4: return v << 4;
	case 5: return v << 5;
	case 6: return v << 6;
	case 7: return v << 7;
	case 8: return v << 8;
	case 9: return v << 9;
	case 10: return v << 10;
	case 11: return v << 11;
	case 12: return v << 12;
	case 13: return v << 13;
	case 14: return v << 14;
	default: __builtin_unreachable();
	}
}

#define SHR(v, n) Shr((v), (n))
#define SHL(v, n) Shl((v), (n))
#define MASK(n)   ((unsigned) low_mask[n])
#else
#define SHR(v, n) ((v) >> (n))
#define SHL(v, n) ((v) << (n))
#define MASK(n)   ((1u << (n)) - 1)
#endif

// Make at least n bits available (n <= 24). Past the end of the input the
// stream reads as zeros, because the table look-up peeks further than the
// code it finds; whether any of those zeros were actually used is checked
// when the stream ends (Overran).
static inline void Need(bits_t *b, unsigned n)
{
	while (b->nbits < n) {
		uint32_t byte = 0;

		if (b->in != b->in_end)
			byte = *b->in++;
		else
			++b->pad;
		b->bits |= byte << b->nbits;
		b->nbits += 8;
	}
}

static inline unsigned Take(bits_t *b, unsigned n)
{
	unsigned v;

	Need(b, n);
	v = b->bits & ((1u << n) - 1);
	b->bits >>= n;
	b->nbits -= n;
	return v;
}

// True once bits that were never in the input have been consumed.
static inline int Overran(const bits_t *b)
{
	return b->pad * 8 > b->nbits;
}

// Build the decoding tables for n symbols with the given code lengths.
// Returns 0, or -1 for an over-subscribed set of lengths. An incomplete set
// is accepted (a distance code of one symbol is legal); decoding a code that
// was never assigned fails instead.
static int Build(huff_t *h, const uint8_t *lens, unsigned n, unsigned fastbits)
{
	uint16_t offs[MAXBITS + 1];
	unsigned len, sym, code, i;
	int left;

	for (len = 0; len <= MAXBITS; ++len)
		h->count[len] = 0;
	for (sym = 0; sym < n; ++sym)
		++h->count[lens[sym]];

	left = 1;
	for (len = 1; len <= MAXBITS; ++len) {
		left <<= 1;
		left -= h->count[len];
		if (left < 0)
			return -1;
	}

	offs[1] = 0;
	for (len = 1; len < MAXBITS; ++len)
		offs[len + 1] = (uint16_t) (offs[len] + h->count[len]);
	for (sym = 0; sym < n; ++sym)
		if (lens[sym])
			h->symbol[offs[lens[sym]]++] = (uint16_t) sym;

	// The look-up table: every index whose low `len` bits are a code of
	// that length, bit-reversed (codes are packed starting from their most
	// significant bit, the stream is read from the least).
	h->fastbits = (uint8_t) fastbits;
	for (i = 0; i < (1u << fastbits); ++i)
		h->fast[i] = 0;
	code = 0;
	i = 0;
	for (len = 1; len <= MAXBITS; ++len) {
		unsigned k;

		for (k = 0; k < h->count[len]; ++k, ++i, ++code) {
			unsigned rev = 0, c = code, j, n = len;

			if (len > fastbits) {
				// Its first fastbits bits, and where they index.
				c = code >> (len - fastbits);
				n = fastbits;
			}
			for (j = 0; j < n; ++j) {
				rev = (rev << 1) | (c & 1);
				c >>= 1;
			}
			if (len > fastbits) {
				h->fast[rev] = (uint16_t) (LONG | (code >> (len - fastbits)));
				continue;
			}
			for (j = rev; j < (1u << fastbits); j += 1u << len)
				h->fast[j] = (uint16_t) ((len << 12) | h->symbol[i]);
		}
		code <<= 1;
	}

	// Where the canonical walk stands as it reaches the codes longer than
	// the table (Decode's loop, run over the lengths the table covers).
	{
		unsigned first = 0, index = 0;

		for (len = 1; len <= fastbits; ++len) {
			index += h->count[len];
			first = (first + h->count[len]) << 1;
		}
		h->long_first = (uint16_t) first;
		h->long_index = (uint16_t) index;
	}
	return 0;
}

// The next symbol, or -1 for a code the table does not have.
AA_RAMFUNC static int Decode(bits_t *b, const huff_t *h)
{
	unsigned e, len, code, first, index;
	uint32_t bits;

	Need(b, MAXBITS);
	e = h->fast[b->bits & ((1u << h->fastbits) - 1)];
	if (e >= 0x1000u) {
		len = e >> 12;
		b->bits >>= len;
		b->nbits -= len;
		return (int) (e & 0x0FFF);
	}

	// Canonical walk: at each length, the codes of that length are the
	// next count[len] values after the ones already passed.
	bits = b->bits;
	code = first = index = 0;
	for (len = 1; len <= MAXBITS; ++len) {
		unsigned count = h->count[len];

		code |= bits & 1;
		bits >>= 1;
		if (code < first + count) {
			b->bits >>= len;
			b->nbits -= len;
			return h->symbol[index + (code - first)];
		}
		index += count;
		first = (first + count) << 1;
		code <<= 1;
	}
	return -1;
}

// The canonical walk, for a code too long for the look-up table, taken up
// where the table leaves off: `e` is the table's LONG entry for the code's
// first fastbits bits and `bits` the stream after them. The code's length
// in the high half and its symbol in the low, or -1. (It once walked from
// the first bit: 9.5 % of a picture's decoding, by tools/lp_cost.py.)
AA_RAMFUNC static int WalkLong(uint32_t bits, const huff_t *h, unsigned e)
{
	unsigned len, code = (e & (LONG - 1u)) << 1;
	unsigned first = h->long_first, index = h->long_index;

	for (len = h->fastbits + 1u; len <= MAXBITS; ++len) {
		unsigned count = h->count[len];

		code |= bits & 1;
		bits >>= 1;
		if (code < first + count)
			return (int) ((len << 16) | h->symbol[index + (code - first)]);
		index += count;
		first = (first + count) << 1;
		code <<= 1;
	}
	return -1;
}

// A block of Huffman-coded data, to its end-of-block symbol.
//
// This is where the time goes, one trip round the loop per symbol. The bit
// state is kept in locals for the length of the block -- through the struct
// every step would be a memory access, and on the console those are what
// cost -- and both table look-ups are inline. At least 15 bits (the longest
// code, and more than the 13 extra bits a distance can carry) are on hand
// before each of the four reads; two bytes are taken at a time while two
// remain.
#define FILL() do {                                                       \
		if (nbits < MAXBITS) {                                    \
			if (in_end - in >= 2) {                           \
				bits |= SHL((uint32_t) in[0] |            \
				            ((uint32_t) in[1] << 8), nbits); \
				in += 2;                                  \
				nbits += 16;                              \
			} else {                                          \
				do {                                      \
					if (in != in_end)                 \
						bits |= SHL((uint32_t) *in++, nbits); \
					else                              \
						++pad;                    \
					nbits += 8;                       \
				} while (nbits < MAXBITS);                \
			}                                                 \
		}                                                         \
	} while (0)

AA_RAMFUNC static int Codes(bits_t *b, uint8_t *dst, unsigned cap, unsigned *pout)
{
	const uint8_t *in = b->in;
	const uint8_t *in_end = b->in_end;
	uint32_t bits = b->bits;
	unsigned nbits = b->nbits;
	unsigned pad = b->pad;
	uint8_t *to = dst + *pout;
	uint8_t *const end = dst + cap;
	const uint16_t *const lfast = lencode.fast;
	const uint16_t *const dfast = distcode.fast;
	int err = 0;

	for (;;) {
		unsigned e, sym, len, dist;

		FILL();
		e = lfast[bits & ((1u << FASTL) - 1)];
		if (e >= 0x1000u) {
			len = e >> 12;
			sym = e & 0x0FFF;
		} else {
			int r = e ? WalkLong(bits >> FASTL, &lencode, e) : -1;

			if (r < 0) {
				err = AA_INFLATE_ERR_DATA;
				break;
			}
			len = (unsigned) r >> 16;
			sym = (unsigned) r & 0xFFFF;
		}
		bits = SHR(bits, len);
		nbits -= len;

		if (sym < 256) {
			if (to == end) {
				err = AA_INFLATE_ERR_OUTPUT;
				break;
			}
			*to++ = (uint8_t) sym;
			continue;
		}
		if (sym == 256)
			break;

		sym -= 257;
		if (sym >= 29) {
			err = AA_INFLATE_ERR_DATA;
			break;
		}
		FILL();
		len = len_base[sym] + (bits & MASK(len_extra[sym]));
		bits = SHR(bits, len_extra[sym]);
		nbits -= len_extra[sym];

		FILL();
		e = dfast[bits & ((1u << FASTD) - 1)];
		if (e >= 0x1000u) {
			dist = e >> 12;
			sym = e & 0x0FFF;
		} else {
			int r = e ? WalkLong(bits >> FASTD, &distcode, e) : -1;

			if (r < 0) {
				err = AA_INFLATE_ERR_DATA;
				break;
			}
			dist = (unsigned) r >> 16;
			sym = (unsigned) r & 0xFFFF;
		}
		bits = SHR(bits, dist);
		nbits -= dist;
		if (sym >= MAXDCODES) {
			err = AA_INFLATE_ERR_DATA;
			break;
		}
		FILL();
		dist = dist_base[sym] + (bits & MASK(dist_extra[sym]));
		bits = SHR(bits, dist_extra[sym]);
		nbits -= dist_extra[sym];

		if (dist > (unsigned) (to - dst)) {
			err = AA_INFLATE_ERR_DATA;
			break;
		}
		if (len > (unsigned) (end - to)) {
			err = AA_INFLATE_ERR_OUTPUT;
			break;
		}
		// Byte by byte: a match may overlap what it writes (a run is
		// distance 1).
		{
			const uint8_t *from = to - dist;
			uint8_t *const stop = to + len - 1;

			// Two bytes a trip, each read after the write before it
			// (a run of distance 1 reads what it has just written):
			// gcc made the byte-at-a-time loop eight instructions a
			// byte (tools/lp_cost.py's counts).
			while (to < stop) {
				uint8_t a = from[0];

				to[0] = a;
				a = from[1];
				to[1] = a;
				to += 2;
				from += 2;
			}
			if (to == stop)
				*to++ = *from;
		}
	}

	b->in = in;
	b->in_end = in_end;
	b->bits = bits;
	b->nbits = nbits;
	b->pad = pad;
	*pout = (unsigned) (to - dst);
	return err;
}

static int Stored(bits_t *b, uint8_t *dst, unsigned cap, unsigned *pout)
{
	unsigned len, nlen, out = *pout;

	// Whole bytes from here: drop the rest of the current one.
	b->bits >>= b->nbits & 7;
	b->nbits -= b->nbits & 7;
	len = Take(b, 16);
	nlen = Take(b, 16);
	if (len != (~nlen & 0xFFFFu))
		return AA_INFLATE_ERR_DATA;
	if (len > cap - out)
		return AA_INFLATE_ERR_OUTPUT;
	while (len--) {
		dst[out++] = (uint8_t) Take(b, 8);
		if (Overran(b))
			return AA_INFLATE_ERR_INPUT;
	}
	*pout = out;
	return 0;
}

static int Fixed(void)
{
	uint8_t lens[FIXLCODES];
	unsigned sym;

	for (sym = 0; sym < 144; ++sym)
		lens[sym] = 8;
	for (; sym < 256; ++sym)
		lens[sym] = 9;
	for (; sym < 280; ++sym)
		lens[sym] = 7;
	for (; sym < FIXLCODES; ++sym)
		lens[sym] = 8;
	if (Build(&lencode, lens, FIXLCODES, FASTL))
		return AA_INFLATE_ERR_DATA;
	for (sym = 0; sym < MAXDCODES; ++sym)
		lens[sym] = 5;
	if (Build(&distcode, lens, MAXDCODES, FASTD))
		return AA_INFLATE_ERR_DATA;
	return 0;
}

static int Dynamic(bits_t *b)
{
	// The order the code-length code's own lengths arrive in.
	static const uint8_t order[19] = {
		16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
	};
	uint8_t lens[MAXLCODES + MAXDCODES];
	unsigned nlen, ndist, ncode, i;

	nlen = Take(b, 5) + 257;
	ndist = Take(b, 5) + 1;
	ncode = Take(b, 4) + 4;
	if (nlen > MAXLCODES || ndist > MAXDCODES)
		return AA_INFLATE_ERR_DATA;

	for (i = 0; i < ncode; ++i)
		lens[order[i]] = (uint8_t) Take(b, 3);
	for (; i < 19; ++i)
		lens[order[i]] = 0;
	// The code-length code borrows the distance table until the real one
	// is built.
	if (Build(&distcode, lens, 19, FASTD))
		return AA_INFLATE_ERR_DATA;

	i = 0;
	while (i < nlen + ndist) {
		int sym = Decode(b, &distcode);
		unsigned rep, val = 0;

		if (sym < 0)
			return AA_INFLATE_ERR_DATA;
		if (sym < 16) {
			lens[i++] = (uint8_t) sym;
			continue;
		}
		if (sym == 16) {
			if (i == 0)
				return AA_INFLATE_ERR_DATA;
			val = lens[i - 1];
			rep = 3 + Take(b, 2);
		} else if (sym == 17) {
			rep = 3 + Take(b, 3);
		} else {
			rep = 11 + Take(b, 7);
		}
		if (i + rep > nlen + ndist)
			return AA_INFLATE_ERR_DATA;
		while (rep--)
			lens[i++] = (uint8_t) val;
	}
	if (lens[256] == 0)
		return AA_INFLATE_ERR_DATA;     // no end-of-block code

	if (Build(&lencode, lens, nlen, FASTL))
		return AA_INFLATE_ERR_DATA;
	if (Build(&distcode, lens + nlen, ndist, FASTD))
		return AA_INFLATE_ERR_DATA;
	return 0;
}

int AA_INFLATE_FN(const uint8_t *src, unsigned src_len, uint8_t *dst,
                  unsigned dst_cap)
{
	bits_t b;
	unsigned out = 0;
	int last, err;

	lencode.fast = len_fast;
	distcode.fast = dist_fast;
	b.in = src;
	b.in_end = src + src_len;
	b.bits = 0;
	b.nbits = 0;
	b.pad = 0;

	do {
		unsigned type;

		last = (int) Take(&b, 1);
		type = Take(&b, 2);
		if (type == 0) {
			err = Stored(&b, dst, dst_cap, &out);
		} else if (type == 1) {
			err = Fixed();
			if (!err)
				err = Codes(&b, dst, dst_cap, &out);
		} else if (type == 2) {
			err = Dynamic(&b);
			if (!err)
				err = Codes(&b, dst, dst_cap, &out);
		} else {
			err = AA_INFLATE_ERR_DATA;
		}
		if (err)
			return Overran(&b) ? AA_INFLATE_ERR_INPUT : err;
		if (Overran(&b))
			return AA_INFLATE_ERR_INPUT;
	} while (!last);

	return (int) out;
}
