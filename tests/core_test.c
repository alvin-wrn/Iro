#include "core/json.h"
#include "core/sha256.h"
#include "platform/fs.h"
#include "test.h"

static bool parses(const char *s)
{
    JsonDoc d;
    bool ok = json_parse(&d, s, strlen(s));
    if (ok) json_free(&d);
    return ok;
}

int main(void)
{
    char hex[65];
    sha256_hex("", 0, hex);
    CHECK(!strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    sha256_hex("abc", 3, hex);
    CHECK(!strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, hex);
    CHECK(!strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));

    JsonDoc d;
    const char *t = "{\"a\":[1,-2.5e1,true,null],\"b\":{\"c\":\"x\\u00f1\\ud83d\\ude00\\n\"}}";
    CHECK(json_parse(&d, t, strlen(t)));
    CHECK(json_get(d.root, "a")->count == 4);
    CHECK(json_get(d.root, "a")->child->next->num == -25);
    CHECK(!strcmp(json_str(json_get(d.root, "b"), "c", ""), "x\xC3\xB1\xF0\x9F\x98\x80\n"));
    CHECK(json_num(d.root, "nothing", 7) == 7);
    json_free(&d);
    CHECK(!parses(""));
    CHECK(!parses("{"));
    CHECK(!parses("{\"a\":1,}"));
    CHECK(!parses("[1 2]"));
    CHECK(!parses("\"no end"));
    CHECK(!parses("{} x"));
    static char deep[100001];
    memset(deep, 0x5B, 100000);             /* [[[[...: must not use up the stack */
    CHECK(!parses(deep));

    JsonOut w = { 0 };
    jw_begin(&w, NULL, 0x7B);
    jw_str(&w, "s", "a\"\\\n\xC3\xB1");
    jw_num(&w, "n", 1.5);
    jw_end(&w, 0x7D);
    CHECK(json_parse(&d, w.sb.s, w.sb.n));
    CHECK(!strcmp(json_str(d.root, "s", ""), "a\"\\\n\xC3\xB1"));
    CHECK(json_num(d.root, "n", 0) == 1.5);
    json_free(&d);

    char small[4];
    str_copy(small, sizeof small, "ab\xC3\xB1");    /* the last letter does not fit whole */
    CHECK(!strcmp(small, "ab"));
    u32 c;
    CHECK(parse_hex_color("#d9c6b0", &c) && c == 0xFFD9C6B0);
    CHECK(!parse_hex_color("#d9c6", &c));

    /* what a catalog must not be able to write to */
    CHECK(fs_path_is_safe("a/b.dll"));
    CHECK(!fs_path_is_safe("../a"));
    CHECK(!fs_path_is_safe("a/../../b"));
    CHECK(!fs_path_is_safe("C:/a"));
    CHECK(!fs_path_is_safe("/a"));
    CHECK(!fs_path_is_safe("a\\b"));
    CHECK(!fs_path_is_safe(""));
    return REPORT("core");
}
