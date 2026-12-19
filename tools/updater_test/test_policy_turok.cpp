/* test_policy_turok.cpp -- the 3DS self-updater's decisions on Turok's own archive.org item.
 *
 * Built and run by tools/test_updater_policy.sh (host g++, ASan + UBSan), against the library's pure policy
 * header third_party/3ds-updater/src/updater_policy.h and a real response of
 * https://archive.org/metadata/turok3ds-port captured 2026-12-18 (fixtures/; uploader address replaced).
 *
 * That response has every shape that has broken a sibling's updater: "alternate_locations" (a dir of another
 * data centre) before the item's own d1/dir, the item torrent's "source":"metadata" inside "files" before the
 * top-level "metadata", and -- Turok's own -- "history/files/turok.cia.~N~" entries that contain the artifact's
 * name. The library must take the version only from the top-level metadata, the artifact only from the entry
 * named exactly turok.cia, and offer by version. */

#include "updater_policy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace updater_policy;

static int failures = 0;

#define CHECK(cond, what) \
	do { if (cond) printf("  ok   %s\n", what); \
	     else { printf("  FAIL %s (%s:%d)\n", what, __FILE__, __LINE__); failures++; } } while (0)

static char *slurp(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f) return nullptr;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	rewind(f);
	char *b = (char *)malloc((size_t)n + 1);
	if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = nullptr; }
	if (b) b[n] = '\0';
	fclose(f);
	return b;
}

static ArchiveFacts facts(const char *remote, int l0, int l1, int l2, unsigned long long size,
                          unsigned long long mtime, unsigned long long bsize, unsigned long long bmtime)
{
	ArchiveFacts f = {};
	f.have_version = remote && parse_version(remote, f.remote);
	f.local[0] = l0; f.local[1] = l1; f.local[2] = l2;
	f.size = size; f.mtime = mtime; f.base_size = bsize; f.base_mtime = bmtime;
	return f;
}

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : "fixtures";
	char path[512];
	snprintf(path, sizeof path, "%s/archive_turok3ds-port_2026-12-18.json", dir);
	char *json = slurp(path);
	printf("turok3ds-port metadata (2026-12-18)\n");
	CHECK(json != nullptr, "fixture loads");
	if (!json) return 1;

	char v[32] = "";
	CHECK(archive_metadata_version(json, v, sizeof v), "item version found");
	CHECK(strcmp(v, "2.1.0") == 0, "item version is 2.1.0 (top-level metadata, not the torrent's source:metadata)");

	const char *b = nullptr, *e = nullptr;
	CHECK(json_named_object(json, "turok.cia", &b, &e), "turok.cia entry found");
	if (b && e) {
		size_t span = (size_t)(e - b);
		char *obj = (char *)malloc(span + 1);
		memcpy(obj, b, span);
		obj[span] = '\0';
		char size_s[32] = "", mtime_s[32] = "", name[64] = "";
		json_string(obj, "size", size_s, sizeof size_s, nullptr);
		json_string(obj, "mtime", mtime_s, sizeof mtime_s, nullptr);
		json_string(obj, "name", name, sizeof name, nullptr);
		CHECK(strcmp(name, "turok.cia") == 0, "the entry is turok.cia itself, not history/files/turok.cia.~N~");
		CHECK(strcmp(size_s, "11162560") == 0, "size is the published 2.1.0 CIA's (11162560)");
		CHECK(strcmp(mtime_s, "1797631566") == 0, "mtime is the published 2.1.0 CIA's");
		free(obj);
	}

	char url[512] = "";
	CHECK(archive_direct_url(json, "turok.cia", url, sizeof url), "direct URL built");
	CHECK(strcmp(url, "https://ia600102.us.archive.org/32/items/turok3ds-port/turok.cia") == 0,
	      "direct URL is d1 + the item's own dir (not alternate_locations' /0/items)");

	printf("offer policy against the published 2.1.0\n");
	const unsigned long long sz = 11162560ull, mt = 1797631566ull;
	CHECK(decide_archive(facts(v, 2, 1, 0, sz, mt, 0, 0)) == ArchiveVerdict::NotNewer,
	      "a 2.1.0 build is not offered 2.1.0 (no baseline yet)");
	CHECK(decide_archive(facts(v, 2, 1, 0, sz, mt, sz, mt)) == ArchiveVerdict::NotNewer,
	      "a 2.1.0 build is not offered 2.1.0 (baseline = hosted)");
	CHECK(decide_archive(facts(v, 2, 0, 0, sz, mt, 0, 0)) == ArchiveVerdict::Offer,
	      "a 2.0.0 build is offered 2.1.0");
	CHECK(decide_archive(facts(v, 2, 2, 0, sz, mt, 0, 0)) == ArchiveVerdict::NotNewer,
	      "a 2.2.0 build is never offered the older 2.1.0");
	CHECK(decide_archive(facts("2.2.0", 2, 1, 0, sz, mt, sz, mt)) == ArchiveVerdict::NotNewer,
	      "version moved ahead of its bytes: the recorded artifact is not re-offered");
	CHECK(decide_archive(facts("2.2.0", 2, 1, 0, sz + 4096, mt + 60, sz, mt)) == ArchiveVerdict::Offer,
	      "version and bytes both moved: offered");
	CHECK(decide_archive(facts(nullptr, 2, 1, 0, sz, mt, 0, 0)) == ArchiveVerdict::Bootstrap,
	      "no usable version, no baseline: record, never a blind re-download");

	printf("versions (RELEASE_VERSION and GitHub tags)\n");
	int a[3], c[3];
	CHECK(parse_version("2.10.0", a) && a[0] == 2 && a[1] == 10 && a[2] == 0, "2.10.0 parses");
	CHECK(parse_version("v2.9.0", c) && compare_version(a, c) > 0, "2.10.0 is newer than v2.9.0 (numeric, not text)");
	CHECK(parse_version("2.2", c) && c[2] == 0, "a missing field is 0");
	CHECK(!parse_version("latest", c), "no number: not a version");
	CHECK(parse_version("2.999999999.0", c) && c[1] == VERSION_FIELD_MAX, "a huge field clamps instead of overflowing");

	printf("every truncation of the response (a dropped connection)\n");
	{
		size_t n = strlen(json);
		const char *mark = strstr(json, "\"version\":\"2.1.0\"");
		size_t whole = mark ? (size_t)(mark - json) + strlen("\"version\":\"2.1.0\"") : n;
		int wrong = 0, found = 0;
		for (size_t cut = 0; cut < n; cut++) {
			char *part = (char *)malloc(cut + 1);
			memcpy(part, json, cut);
			part[cut] = '\0';
			char vv[32] = "";
			if (archive_metadata_version(part, vv, sizeof vv)) {
				found++;
				if (cut < whole || strcmp(vv, "2.1.0") != 0) wrong++;
			}
			const char *bb, *ee;
			(void)json_named_object(part, "turok.cia", &bb, &ee);
			char uu[512];
			(void)archive_direct_url(part, "turok.cia", uu, sizeof uu);
			free(part);
		}
		CHECK(wrong == 0, "a cut response never yields a version it did not carry whole");
		printf("       (%d of %zu cuts carried the whole version member)\n", found, n);
	}

	free(json);
	printf(failures ? "test_policy_turok: FAIL (%d)\n" : "test_policy_turok: PASS\n", failures);
	return failures ? 1 : 0;
}
