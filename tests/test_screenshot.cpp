// 螢幕擷取的純函式測試 (Base64 / 基本認證 / BMP 檔頭 / 固定時間比較)
#define SCREENSHOT_HOST_TEST
#include <cstdio>
#include "../logic/screenshot.h"
using namespace screenshot;
static int fails = 0;
#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static uint32_t r32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24); }
static uint16_t r16(const uint8_t *p) { return p[0] | (p[1] << 8); }
int main()
{
    CK(base64("") == "" && base64("f") == "Zg==" && base64("fo") == "Zm8=" && base64("foo") == "Zm9v");          // RFC 4648 測試向量
    CK(base64("foob") == "Zm9vYg==" && base64("fooba") == "Zm9vYmE=" && base64("foobar") == "Zm9vYmFy");
    CK(base64("Aladdin:open sesame") == "QWxhZGRpbjpvcGVuIHNlc2FtZQ==");                                     // RFC 7617 範例
    CK(basic_token("Aladdin", "open sesame") == "Basic QWxhZGRpbjpvcGVuIHNlc2FtZQ==");
    CK(secure_equal("abc", "abc") && !secure_equal("abc", "abd") && !secure_equal("abc", "ab") && secure_equal("", ""));
    uint8_t h[BMP_HEADER_BYTES];
    bmp_header(h, 480, 480);
    CK(h[0] == 'B' && h[1] == 'M');
    CK(r32(h + 2) == 66 + 480 * 480 * 2 && r32(h + 10) == 66 && r32(h + 14) == 40);
    CK(r32(h + 18) == 480 && (int32_t) r32(h + 22) == -480);                                                 // 高度為負: 由上往下
    CK(r16(h + 26) == 1 && r16(h + 28) == 16 && r32(h + 30) == 3 && r32(h + 34) == 480 * 480 * 2);
    CK(r32(h + 54) == 0xF800 && r32(h + 58) == 0x07E0 && r32(h + 62) == 0x001F);                            // RGB565 位元遮罩
    CK(((480 * 2) % 4) == 0);                                                                                 // 每列位元組數為 4 的倍數 (BMP 列對齊)
    CK(strlen(INDEX_HTML) > 100 && strstr(INDEX_HTML, "screenshot.bmp") != nullptr);
    if (!fails) printf("screenshot helpers OK\n");
    return fails ? 1 : 0;
}
