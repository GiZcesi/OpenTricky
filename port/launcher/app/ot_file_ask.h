/*
 * ot_file_ask.h -- one file or folder window at a time for the whole launcher.
 *
 * The window runs on a thread of its own and answers from there, once: a path, or none (cancelled, refused by the
 * system, its thread not started). begin() is refused while one is asked for or open, from the press on (Windows may
 * take seconds to show it), and the answer alone lifts that: whatever way the window ends, the next press opens one.
 * An answer is known by its ask's number: a late or a second one of an earlier window changes nothing.
 */
#ifndef OT_FILE_ASK_H
#define OT_FILE_ASK_H

#include <mutex>
#include <string>

class OtFileAsk {
public:
    /* A window about to be asked for: its number, or 0 when one already is. */
    unsigned begin()
    {
        std::lock_guard<std::mutex> lock(mu);
        if (state != NONE) return 0;
        state = ASKED;
        dropped = false;
        path.clear();
        if (++number == 0) number = 1;
        return number;
    }
    /* From any thread: the window `n` is over, with a path or none (nullptr, ""). False: not the one asked for. */
    bool answer(unsigned n, const char *chosen)
    {
        std::lock_guard<std::mutex> lock(mu);
        if (state != ASKED || n != number) return false;
        path = chosen ? chosen : "";
        state = ANSWERED;
        return true;
    }
    /* The answer is not wanted any more (a race starts): the window counts as open until it is over. */
    void drop()
    {
        std::lock_guard<std::mutex> lock(mu);
        if (state != NONE) dropped = true;
    }
    /* The answer, once ("": nothing chosen, or not wanted any more); another window may be asked for from now. */
    bool take(std::string &chosen)
    {
        std::lock_guard<std::mutex> lock(mu);
        if (state != ANSWERED) return false;
        chosen = dropped ? std::string() : path;
        path.clear();
        state = NONE;
        return true;
    }
    bool open() const { std::lock_guard<std::mutex> lock(mu); return state != NONE; }
    bool unwanted() const { std::lock_guard<std::mutex> lock(mu); return state != NONE && dropped; }

private:
    enum State { NONE, ASKED, ANSWERED };
    mutable std::mutex mu;
    State state = NONE;
    bool dropped = false;
    unsigned number = 0;
    std::string path;
};

#endif /* OT_FILE_ASK_H */
