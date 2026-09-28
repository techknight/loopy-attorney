// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Host harness: runs the hardware-free core (src/) natively, under the
// sanitisers, so it can be tested without a Loopy or an emulator.
//
//   aahost selftest       the core's self-checks; exit status 0 when all pass
//   aahost walk RESIDENT SECTION [MESSAGE]   run a script section (dumps
//                         from tools/aa_mes.py --dump) and report how far
//                         the interpreter gets
//   aahost inflate FILE [alt]   unpack a container of DEFLATE streams the
//                         tools wrote, printing each result's length and
//                         hash; alt selects the decoder's other variant
//   aahost route RESIDENT SECTION CASE [FILE]   play the baked route of
//                         case CASE (host/route.c) and report where it
//                         got to
//
// Commands are added as the core grows (frames, golden, walk).
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aa_inflate.h"
#include "aa_screen.h"

#include "check.h"
#include "walk.h"

#include "inflate_vectors.h"

// The decoder's other inner-loop variant (host/inflate_alt.c), and the one
// the tests and the inflate command are currently pointed at.
int aa_inflate_alt(const uint8_t *src, unsigned src_len, uint8_t *dst,
                  unsigned dst_cap);
static int (*decoder)(const uint8_t *, unsigned, uint8_t *, unsigned) = aa_inflate;

int failures;

static void test_screen(void)
{
	// The view and the strip tile the screen exactly.
	CHECK(AA_VIEW_W == AA_SCREEN_W && AA_STRIP_W == AA_SCREEN_W);
	CHECK(AA_VIEW_H + AA_STRIP_H == AA_SCREEN_H);
	CHECK(AA_STRIP_Y == AA_VIEW_Y + AA_VIEW_H);

	CHECK(aa_in_view(0, 0, 256, 192));
	CHECK(!aa_in_view(0, 0, 256, 193));
	CHECK(!aa_in_view(-1, 0, 8, 8));
	CHECK(!aa_in_view(0, 0, 0, 8));
	CHECK(aa_in_strip(0, 192, 256, 32));
	CHECK(!aa_in_strip(0, 191, 8, 8));
	CHECK(!aa_in_strip(0, 192, 256, 33));
}

static uint32_t fnv1a(const uint8_t *p, unsigned n)
{
	uint32_t h = 0x811C9DC5u;

	while (n--)
		h = (h ^ *p++) * 0x01000193u;
	return h;
}

// A DEFLATE bit stream, written the way the format packs it: fields from
// the least significant bit, Huffman codes from their most significant.
typedef struct {
	uint8_t *out;
	unsigned bitpos;
} bitw_t;

static void put_bits(bitw_t *w, unsigned v, unsigned n)
{
	unsigned i;

	for (i = 0; i < n; ++i, ++w->bitpos) {
		if ((w->bitpos & 7) == 0)
			w->out[w->bitpos >> 3] = 0;
		w->out[w->bitpos >> 3] |= (uint8_t) (((v >> i) & 1u) << (w->bitpos & 7));
	}
}

static void put_code(bitw_t *w, unsigned code, unsigned n)
{
	while (n--)
		put_bits(w, (code >> n) & 1u, 1);
}

static void test_inflate(void)
{
	static uint8_t out[70016];
	static uint8_t far_in[32768 + 64];
	unsigned i, k, n;
	bitw_t w;
	uint32_t x = 88172645u;

	for (i = 0; i < sizeof inflate_vectors / sizeof inflate_vectors[0]; ++i) {
		int got = decoder(inflate_vectors[i].packed,
		                     inflate_vectors[i].packed_len, out, sizeof out);

		if (got != (int) inflate_vectors[i].raw_len ||
		    fnv1a(out, (unsigned) got) != inflate_vectors[i].raw_fnv1a) {
			printf("FAIL inflate vector %s: returned %d\n",
			       inflate_vectors[i].name, got);
			++failures;
		}
		// The same stream cut short, and unpacked into too little room.
		if (inflate_vectors[i].packed_len > 4) {
			CHECK(decoder(inflate_vectors[i].packed,
			                 inflate_vectors[i].packed_len - 3, out,
			                 sizeof out) == AA_INFLATE_ERR_INPUT);
			CHECK(decoder(inflate_vectors[i].packed,
			                 inflate_vectors[i].packed_len, out,
			                 inflate_vectors[i].raw_len - 1) ==
			      AA_INFLATE_ERR_OUTPUT);
		}
	}

	// The longest reach the format has: 32768 stored bytes, then one match
	// of the greatest length (258, symbol 285) at the greatest distance
	// (32768: symbol 29 with all thirteen extra bits set), in a block of
	// fixed codes. 285 is the 8-bit code 0xC5, a distance symbol is its
	// five bits, end-of-block is seven zeros.
	far_in[0] = 0x00;                       // not last, stored (byte-aligned)
	far_in[1] = 0x00; far_in[2] = 0x80;     // LEN 32768
	far_in[3] = 0xFF; far_in[4] = 0x7F;     // its complement
	for (k = 0; k < 32768; ++k) {
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		far_in[5 + k] = (uint8_t) x;
	}
	w.out = far_in + 5 + 32768;
	w.bitpos = 0;
	put_bits(&w, 1, 1);                     // last block
	put_bits(&w, 1, 2);                     // fixed codes
	put_code(&w, 0xC5, 8);                  // length 258
	put_code(&w, 29, 5);                    // distance 24577..32768
	put_bits(&w, 8191, 13);                 // 24577 + 8191 = 32768
	put_code(&w, 0, 7);                     // end of block
	n = 5 + 32768 + ((w.bitpos + 7) >> 3);
	CHECK(decoder(far_in, n, out, sizeof out) == 32768 + 258);
	CHECK(memcmp(out, far_in + 5, 32768) == 0);
	CHECK(memcmp(out + 32768, far_in + 5, 258) == 0);
	// One byte further back than anything written: refused.
	w.bitpos = 0;
	put_bits(&w, 1, 1);
	put_bits(&w, 1, 2);
	put_code(&w, 0xC5, 8);
	put_code(&w, 29, 5);
	put_bits(&w, 8191, 13);
	put_code(&w, 0, 7);
	far_in[1] = 0xFF; far_in[2] = 0x7F;     // LEN 32767: the match now
	far_in[3] = 0x00; far_in[4] = 0x80;     // reaches before the start
	memmove(far_in + 5 + 32767, far_in + 5 + 32768, (w.bitpos + 7) >> 3);
	CHECK(decoder(far_in, n - 1, out, sizeof out) == AA_INFLATE_ERR_DATA);

	// The block type that does not exist, and no input at all.
	{
		static const uint8_t reserved[] = { 0x07 };

		CHECK(decoder(reserved, 1, out, sizeof out) == AA_INFLATE_ERR_DATA);
		CHECK(decoder(reserved, 0, out, sizeof out) == AA_INFLATE_ERR_INPUT);
	}
}

static int selftest(void)
{
	test_screen();
	test_text();
	test_sound();
	test_frame();
	test_anim();
	test_pointer();
	test_mouse();
	test_slots();
	test_spot();
	test_vm();
	decoder = aa_inflate;
	test_inflate();
	decoder = aa_inflate_alt;
	test_inflate();
	decoder = aa_inflate;
	if (failures) {
		printf("selftest: %d failure(s)\n", failures);
		return 1;
	}
	printf("selftest ok\n");
	return 0;
}

// aahost inflate FILE: unpack every stream in a container the tools wrote
// (tools/aa_pack_check.py) and print each result's length and hash, for the
// tools to compare with what they packed. The container: u32 count, then
// per stream u32 packed length, u32 unpacked length, the packed bytes; all
// little-endian.
static uint32_t rd32(const uint8_t *p)
{
	return p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) |
	       ((uint32_t) p[3] << 24);
}

static int inflate_file(const char *path)
{
	FILE *fh = fopen(path, "rb");
	uint8_t *buf, *out = NULL;
	long size;
	uint32_t count, i;
	size_t at = 4, out_cap = 0;
	int bad = 0;

	if (!fh) {
		fprintf(stderr, "aahost: cannot open %s\n", path);
		return 2;
	}
	fseek(fh, 0, SEEK_END);
	size = ftell(fh);
	fseek(fh, 0, SEEK_SET);
	buf = malloc((size_t) size);
	if (!buf || fread(buf, 1, (size_t) size, fh) != (size_t) size || size < 4) {
		fprintf(stderr, "aahost: cannot read %s\n", path);
		fclose(fh);
		free(buf);
		return 2;
	}
	fclose(fh);

	count = rd32(buf);
	for (i = 0; i < count; ++i) {
		uint32_t packed, raw;
		int got;

		if (at + 8 > (size_t) size)
			break;
		packed = rd32(buf + at);
		raw = rd32(buf + at + 4);
		at += 8;
		if (at + packed > (size_t) size)
			break;
		if (raw + 1 > out_cap) {
			// one byte over, so a stream that unpacks to too much shows
			free(out);
			out_cap = raw + 1;
			out = malloc(out_cap);
		}
		got = decoder(buf + at, packed, out, raw + 1);
		printf("%u %d %08x\n", (unsigned) i, got,
		       got >= 0 ? (unsigned) fnv1a(out, (unsigned) got) : 0u);
		if (got != (int) raw)
			bad = 1;
		at += packed;
	}
	if (i != count) {
		fprintf(stderr, "aahost: %s is truncated\n", path);
		bad = 1;
	}
	free(out);
	free(buf);
	return bad;
}

int main(int argc, char **argv)
{
	if (argc >= 2 && strcmp(argv[1], "selftest") == 0)
		return selftest();
	if (argc >= 3 && strcmp(argv[1], "inflate") == 0) {
		if (argc >= 4 && strcmp(argv[3], "alt") == 0)
			decoder = aa_inflate_alt;
		return inflate_file(argv[2]);
	}
	if (argc >= 4 && strcmp(argv[1], "walk") == 0)
		return Walk(argv[2], argv[3],
		            argc >= 5 ? (unsigned) strtoul(argv[4], 0, 0) : 0x80u, 0);
	if (argc >= 5 && strcmp(argv[1], "invest") == 0)
		return Walk(argv[2], argv[3], 0x80u, (unsigned) strtoul(argv[4], 0, 0));
	if (argc >= 5 && strcmp(argv[1], "route") == 0)
		return Route(argv[2], argv[3], (unsigned) strtoul(argv[4], 0, 0),
		             argc >= 6 ? argv[5] : 0);
	fprintf(stderr, "usage: aahost selftest | inflate FILE [alt] | "
	                "walk RESIDENT SECTION [MESSAGE] | "
	                "invest RESIDENT SECTION NUMBER | "
	                "route RESIDENT SECTION CASE [FILE]\n");
	return 2;
}
