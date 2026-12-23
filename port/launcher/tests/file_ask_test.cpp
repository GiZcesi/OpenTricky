/* Host test of ot_file_ask.h: one file window at a time, and every way it ends lets the next one open. No window. */
#include "ot_file_ask.h"

#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

static int g_ok = 0, g_bad = 0;
#define CHECK(x) do { if (x) g_ok++; else { g_bad++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

int main()
{
    OtFileAsk a;
    std::string p = "?";
    CHECK(!a.open() && !a.take(p) && p == "?");

    /* ten presses: one window; its file, once */
    unsigned n = a.begin();
    CHECK(n != 0 && a.open());
    for (int i = 0; i < 9; i++) CHECK(a.begin() == 0);
    CHECK(!a.take(p));
    CHECK(a.answer(n, "C:\\a.png"));
    CHECK(a.begin() == 0);                       /* answered, not read yet: still that one */
    CHECK(a.take(p) && p == "C:\\a.png");
    CHECK(!a.open() && !a.take(p));

    /* cancelled; an error */
    n = a.begin();
    CHECK(n != 0 && a.answer(n, nullptr) && a.take(p) && p.empty() && !a.open());
    n = a.begin();
    CHECK(n != 0 && a.answer(n, "") && a.take(p) && p.empty() && !a.open());

    /* a second answer, and one of an earlier window: nothing changes */
    n = a.begin();
    CHECK(a.answer(n, "x") && !a.answer(n, "y"));
    CHECK(a.take(p) && p == "x" && !a.answer(n, "z") && !a.open());
    unsigned m = a.begin();
    CHECK(m != 0 && m != n && !a.answer(n, "old") && a.open());
    CHECK(a.answer(m, "new") && a.take(p) && p == "new");

    /* a race starts: the window counts until it is over, its file is ignored; the next one's is not */
    a.drop();
    CHECK(!a.open() && !a.unwanted());
    n = a.begin();
    CHECK(!a.unwanted());
    a.drop();
    CHECK(a.unwanted() && a.begin() == 0);
    CHECK(a.answer(n, "late") && a.take(p) && p.empty() && !a.open() && !a.unwanted());
    n = a.begin();
    CHECK(a.answer(n, "b") && a.take(p) && p == "b");
    n = a.begin();
    CHECK(a.answer(n, "c"));
    a.drop();                                    /* chosen just before the race */
    CHECK(a.take(p) && p.empty());

    /* answers from their own threads while the launcher presses: never two at once, every ask answered */
    std::atomic<int> up{ 0 }, most{ 0 };
    int opened = 0, got = 0;
    std::vector<std::thread> th;
    for (int i = 0; i < 200000 && opened < 300; i++) {
        if (unsigned k = a.begin()) {
            opened++;
            int u = ++up;
            if (u > most) most = u;
            th.emplace_back([&a, &up, k]() { std::this_thread::yield(); up--; a.answer(k, "t"); });
        } else {
            std::this_thread::yield();
        }
        if (a.take(p)) got++;
    }
    for (std::thread &t : th) t.join();
    if (a.take(p)) got++;
    CHECK(most == 1 && opened > 1 && got == opened && !a.open());

    printf("ot_file_ask: %d ok, %d failed\n", g_ok, g_bad);
    return g_bad ? 1 : 0;
}
