// 匯流排序列器的電腦端測試 (不含硬體部分)
#define GH566_OUT_HOST_TEST
#include <cstdio>
#include "../logic/gh566_out.h"
using namespace gh566_out;
static int fails = 0;
#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static Frame run(Sequencer &s, int n) { Frame f; for (int i = 0; i < n; i++) f = s.next(); return f; }
static bool is(const Frame &f, int n, int w1, int w2 = 0) { return f.valid && f.n == n && f.w1 == w1 && (n == 8 || f.w2 == w2); }

int main()
{
    // 待機
    { Sequencer s; CK(is(s.next(), 8, 0x00)); s.set_light(true); CK(is(s.next(), 8, 0x40)); s.set_light(false); CK(is(s.next(), 8, 0x00)); }
    // 換氣 (弱): E1 00 x299 -> E1 20 x299 -> E1 10
    { Sequencer s; s.set_target(T_WEAK);
      CK(is(s.next(), 16, 0xE1, 0x00)); run(s, 297); CK(is(s.next(), 16, 0xE1, 0x00));          // 第 299 個畫面仍是 E1 00
      CK(is(s.next(), 16, 0xE1, 0x20)); run(s, 297); CK(is(s.next(), 16, 0xE1, 0x20));          // 第 598 個
      CK(is(s.next(), 16, 0xE1, 0x10)); CK(is(run(s, 5000), 16, 0xE1, 0x10)); }
    // 換氣 (強) / 24HR: E1 00 x299 -> E1 20
    { Sequencer s; s.set_target(T_STRONG); run(s, 299); CK(is(s.next(), 16, 0xE1, 0x20)); }
    // 涼風 / 乾燥 / 暖房(沐浴前)
    { Sequencer s; s.set_target(T_COOL);  run(s, 299); CK(is(s.next(), 16, 0xD2, 0x05)); }
    { Sequencer s; s.set_target(T_DRY);   CK(is(s.next(), 16, 0x2D, 0x00)); run(s, 298); CK(is(s.next(), 16, 0x2D, 0x0D)); }
    { Sequencer s; s.set_target(T_HEAT);  CK(is(s.next(), 16, 0x78, 0x00)); run(s, 298); CK(is(s.next(), 16, 0x78, 0x0D)); }
    // 暖房(沐浴中): 1E 00 x299 -> 1E 0D x299 -> 1E 0E x400 -> 1E 8E
    { Sequencer s; s.set_target(T_BATH);
      CK(is(s.next(), 16, 0x1E, 0x00)); run(s, 298); CK(is(s.next(), 16, 0x1E, 0x0D));
      run(s, 298); CK(is(s.next(), 16, 0x1E, 0x0E)); run(s, 399); CK(is(s.next(), 16, 0x1E, 0x8E)); }
    // 燈只是最後一個位元組的 0x40 (16 時脈 = 第二字)
    { Sequencer s; s.set_target(T_COOL); s.set_light(true); CK(is(s.next(), 16, 0xD2, 0x40)); run(s, 298); CK(is(s.next(), 16, 0xD2, 0x45)); }
    // 非熱源停止: 55 00 x199 -> 待機
    { Sequencer s; s.set_target(T_WEAK); run(s, 10); s.set_target(T_NONE);
      CK(is(s.next(), 16, 0x55, 0x00)); run(s, 198); CK(is(s.next(), 8, 0x00)); }
    // 熱源停止: 55 06 x199 -> 8 時脈 06 x2644 -> 待機
    { Sequencer s; s.set_target(T_DRY); run(s, 400); s.set_target(T_NONE);
      CK(is(s.next(), 16, 0x55, 0x06)); run(s, 198); CK(is(s.next(), 8, 0x06)); run(s, 2643); CK(is(s.next(), 8, 0x00)); }
    // 冷卻中 (T_COOLDOWN) 與停止相同; 非熱源下 T_COOLDOWN 不動作
    { Sequencer s; s.set_target(T_HEAT); run(s, 400); s.set_target(T_COOLDOWN); CK(is(s.next(), 16, 0x55, 0x06)); }
    { Sequencer s; s.set_target(T_WEAK); run(s, 700); s.set_target(T_COOLDOWN); CK(is(s.next(), 16, 0xE1, 0x10)); }
    // 換氣 -> 涼風: 直接切換
    { Sequencer s; s.set_target(T_WEAK); run(s, 700); s.set_target(T_COOL); CK(is(s.next(), 16, 0xD2, 0x00)); }
    // 換氣 -> 乾燥: 先停止回到待機, 再啟動乾燥
    { Sequencer s; s.set_target(T_WEAK); run(s, 700); s.set_target(T_DRY);
      CK(is(s.next(), 16, 0x55, 0x00)); run(s, 198); CK(is(s.next(), 16, 0x2D, 0x00)); CK(s.pending() == T_NONE); }
    // 熱源之間 (沐浴前 <-> 沐浴中 <-> 乾燥): 直接切換, 不冷卻
    { Sequencer s; s.set_target(T_HEAT); run(s, 400); s.set_target(T_BATH); CK(is(s.next(), 16, 0x1E, 0x00)); CK(s.pending() == T_NONE); }
    { Sequencer s; s.set_target(T_BATH); run(s, 1200); s.set_target(T_DRY); CK(is(s.next(), 16, 0x2D, 0x00)); }
    { Sequencer s; s.set_target(T_DRY); run(s, 400); s.set_target(T_HEAT); CK(is(s.next(), 16, 0x78, 0x00)); }
    { Sequencer s; s.direct_heat_switch = false; s.set_target(T_HEAT); run(s, 400); s.set_target(T_BATH);       // 選項關閉: 經由停止 + 散熱
      CK(is(s.next(), 16, 0x55, 0x06)); run(s, 198 + 2644 - 1); CK(is(s.next(), 8, 0x06)); run(s, 3); CK(is(s.next(), 16, 0x1E, 0x00) || is(s.next(), 16, 0x1E, 0x00)); }
    // 熱源 -> 換氣 / 涼風 / 24HR (強換氣): 先冷卻 (停止碼 55 06 + 散熱 8 時脈 06 約 29 秒), 回到待機後才啟動新功能
    for (int t : { (int)T_WEAK, (int)T_COOL, (int)T_STRONG }) {
      for (int from : { (int)T_DRY, (int)T_HEAT, (int)T_BATH }) {
        Sequencer s; s.set_target(from); run(s, 1200); s.set_target(t);
        CK(is(s.next(), 16, 0x55, 0x06) && s.pending() == t);
        run(s, 198); CK(is(s.next(), 8, 0x06));                               // 散熱運轉
        run(s, 2643); Frame f = s.next();                                     // 散熱結束 -> 啟動新功能
        CK(f.valid && (f.n == 8 ? f.w1 == 0x00 : (f.w1 == 0xE1 || f.w1 == 0xD2)));
        Frame g = run(s, 3); CK(g.n == 16 && (g.w1 == 0xE1 || g.w1 == 0xD2) && g.w2 == 0x00);
        CK(s.pending() == T_NONE);
      }
    }
    // 熱源冷卻期間 (T_COOLDOWN) 後切到換氣: 冷卻不中斷
    { Sequencer s; s.set_target(T_DRY); run(s, 400); s.set_target(T_COOLDOWN); run(s, 100); s.set_target(T_WEAK);
      CK(is(s.next(), 16, 0x55, 0x06) && s.pending() == T_WEAK); }
    // 換氣 / 涼風 -> 熱源: 先停止 (約 2 秒) 回到待機, 再啟動; 沒有散熱字
    { Sequencer s; s.set_target(T_COOL); run(s, 700); s.set_target(T_BATH); CK(is(s.next(), 16, 0x55, 0x00)); run(s, 198); CK(is(s.next(), 16, 0x1E, 0x00)); }
    // 停止 / 散熱中要求新的運轉: 等回到待機才啟動 (不中斷散熱)
    { Sequencer s; s.set_target(T_DRY); run(s, 400); s.set_target(T_NONE); run(s, 500);
      s.set_target(T_WEAK); CK(is(s.next(), 8, 0x06) && s.pending() == T_WEAK);
      run(s, 199 + 2644 - 500 - 3); Frame f = s.next(); CK(f.n == 8 || f.w1 == 0xE1);
      Frame g; for (int i = 0; i < 20; i++) g = s.next(); CK(g.w1 == 0xE1); }
    // 等待中又取消: 回到待機後不啟動
    { Sequencer s; s.set_target(T_WEAK); run(s, 10); s.set_target(T_NONE); run(s, 20); s.set_target(T_COOL); s.set_target(T_NONE); run(s, 300); CK(is(s.next(), 8, 0x00)); }
    // 同一個目標重複設定不會重新啟動
    { Sequencer s; s.set_target(T_WEAK); run(s, 700); s.set_target(T_WEAK); CK(is(s.next(), 16, 0xE1, 0x10)); }
    // 文字
    { Frame f; f.valid = true; f.n = 16; f.w1 = 0x78; f.w2 = 0x0D; CK(describe(f) == "暖房（沐浴前）" && hex_of(f) == "16 時脈 78 0D"); }
    // ---- DET 策略: 無作動 60 秒後放開, 運轉中不放開, 下次啟動才重新拉起 ----
    {
        DetPolicy d; d.set_release_seconds(60);
        CK(d.release_frames == 5859 && d.asserted && d.target_allowed());
        for (int i = 0; i < 5858; i++) d.tick(false);
        CK(d.asserted);
        d.tick(false); CK(!d.asserted && !d.target_allowed());                        // 第 5859 個閒置畫面: 放開
        for (int i = 0; i < 100000; i++) d.tick(false); CK(!d.asserted);               // 一直放開, 直到有需求
        d.tick(true); CK(d.asserted && !d.target_allowed());                           // 有需求: 重新拉起, 但先等主機偵測
        int n = 1; while (!d.target_allowed()) { d.tick(true); n++; } CK(n == 49);     // 約 0.5 秒後才開始運轉
        for (int i = 0; i < 100000; i++) d.tick(true); CK(d.asserted);                 // 運轉中 (有需求) 不放開
        DetPolicy e; e.set_release_seconds(60);
        for (int i = 0; i < 5000; i++) e.tick(false); e.tick(true); for (int i = 0; i < 5000; i++) e.tick(false);
        CK(e.asserted);                                                                // 中途有需求: 閒置時間重新計
    }
    // 整合 (序列器 + DET 策略): 停止後約 60 秒放開; 下次啟動重新拉起並先送待機畫面
    {
        Sequencer sq; DetPolicy d; d.set_release_seconds(60);
        auto step = [&](uint8_t tgt, bool lt) { const bool demand = tgt != T_NONE || lt || sq.busy(); d.tick(demand); sq.set_light(lt);
                                               sq.set_target(d.target_allowed() ? tgt : (uint8_t) T_NONE); return sq.next(); };
        Frame f; for (int i = 0; i < 20000; i++) f = step(T_WEAK, false);
        CK(d.asserted && f.w1 == 0xE1 && f.w2 == 0x10);                                  // 運轉中: 不放開
        step(T_NONE, false);                                                              // 停止 (換氣停止 55 00 x199)
        for (int i = 0; i < 198; i++) f = step(T_NONE, false);
        CK(d.asserted && f.w1 == 0x55);
        f = step(T_NONE, false); CK(d.asserted && f.n == 8);                              // 回到待機
        for (int i = 0; i < 5700; i++) step(T_NONE, false);
        CK(d.asserted);                                                                   // 待機未滿 60 秒: 仍拉起
        for (int i = 0; i < 300; i++) step(T_NONE, false);
        CK(!d.asserted);                                                                  // 滿 60 秒: 放開
        f = step(T_STRONG, false); CK(d.asserted && f.n == 8 && f.w1 == 0x00);            // 下次啟動: 重新拉起, 先送待機畫面
        for (int i = 0; i < 47; i++) f = step(T_STRONG, false); CK(f.n == 8);
        f = step(T_STRONG, false); f = step(T_STRONG, false); CK(f.n == 16 && f.w1 == 0xE1 && f.w2 == 0x00);   // 約 0.5 秒後開始啟動序列
        // 燈也算需求: 燈亮著時不放開
        Sequencer s2; DetPolicy d2; d2.set_release_seconds(60); Frame g;
        auto step2 = [&](uint8_t tgt, bool lt) { const bool demand = tgt != T_NONE || lt || s2.busy(); d2.tick(demand); s2.set_light(lt); s2.set_target(d2.target_allowed() ? tgt : (uint8_t) T_NONE); return s2.next(); };
        for (int i = 0; i < 20000; i++) g = step2(T_NONE, true);
        CK(d2.asserted && g.n == 8 && g.w1 == 0x40);
        for (int i = 0; i < 20000; i++) g = step2(T_NONE, false);
        CK(!d2.asserted);
    }
    if (!fails) printf("gh566 sequencer OK\n");
    return fails ? 1 : 0;
}
