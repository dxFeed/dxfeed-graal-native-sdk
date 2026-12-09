// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The symbols of a subscription read on one thread while another thread changes them (MDAPI-805): the list of
// dxfg_DXFeedSubscription_getSymbols(), dxfg_DXFeedSubscription_getDecoratedSymbols() and their dxfg_v4_ twins is a
// consistent copy, and the process does not corrupt its heap. The Java set of the symbols is a weakly consistent view,
// and DXFeedSubscription.setSymbols() removes the old symbols and adds the new ones one by one, so a reader may see a
// state in the middle of a change ({B}, {C}, {B, C}, ...), and a symbol removed and added again while the view is read
// may even come twice. So every list must hold as many symbols as its size says, each one of those the writer sets.

#include <doctest.h>
#include <dxfg_api.h>

#include "Hub.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dxfg {
namespace test {

namespace {

constexpr int ROUNDS = 200;
constexpr int CALLS = 50;

const Isolate &isolate() {
    static const Isolate instance{};

    return instance;
}

// The symbols the writer sets: {A, B} and {C, D}.
struct Symbols {
    dxfg_string_symbol_t a{{STRING}, "A"};
    dxfg_string_symbol_t b{{STRING}, "B"};
    dxfg_string_symbol_t c{{STRING}, "C"};
    dxfg_string_symbol_t d{{STRING}, "D"};
    dxfg_symbol_t *abElements[2] = {&a.supper, &b.supper};
    dxfg_symbol_t *cdElements[2] = {&c.supper, &d.supper};
    dxfg_symbol_list ab{2, abElements};
    dxfg_symbol_list cd{2, cdElements};
};

// What the reader saw: the failures, and how many times each set of symbols was returned.
class Observed {
    std::mutex mutex_{};
    std::vector<std::string> failures_{};
    std::map<std::string, int> states_{};

  public:
    void fail(const std::string &failure) {
        std::lock_guard<std::mutex> lock(mutex_);

        failures_.push_back(failure);
    }

    void state(const std::string &symbols) {
        std::lock_guard<std::mutex> lock(mutex_);

        ++states_[symbols];
    }

    std::vector<std::string> failures() {
        std::lock_guard<std::mutex> lock(mutex_);

        return failures_;
    }

    std::map<std::string, int> states() {
        std::lock_guard<std::mutex> lock(mutex_);

        return states_;
    }
};

// Checks a returned list: as many elements as its size says, each a string symbol of A..D. Writes the sorted symbols
// (or the failure) to the observed results.
void check(const char *function, const dxfg_symbol_list *list, Observed &observed) {
    if (list == nullptr) {
        observed.fail(std::string(function) + ": NULL list");

        return;
    }

    if (list->size < 0) {
        observed.fail(std::string(function) + ": size " + std::to_string(list->size));

        return;
    }

    if (list->size > 0 && list->elements == nullptr) {
        observed.fail(std::string(function) + ": NULL elements of size " + std::to_string(list->size));

        return;
    }

    std::string symbols{};

    for (int32_t i = 0; i < list->size; ++i) {
        const dxfg_symbol_t *element = list->elements[i];

        if (element == nullptr) {
            observed.fail(std::string(function) + ": element " + std::to_string(i) + " of " +
                          std::to_string(list->size) + " is NULL");

            return;
        }

        const char *symbol = element->type == STRING
                                 ? reinterpret_cast<const dxfg_string_symbol_t *>(element)->symbol
                                 : nullptr;

        if (symbol == nullptr || std::strlen(symbol) != 1 || symbol[0] < 'A' || symbol[0] > 'D') {
            observed.fail(std::string(function) + ": unexpected element " + std::to_string(i) + " (" +
                          (symbol != nullptr ? symbol : "not a string symbol") + ")");

            return;
        }

        symbols += symbol[0];
    }

    std::sort(symbols.begin(), symbols.end());
    observed.state("{" + symbols + "}");
}

// Calls one of the four functions that return the symbols and checks the list.
void readSymbols(graal_isolatethread_t *thread, dxfg_subscription_t *subscription, int call, Observed &observed) {
    switch (call % 4) {
    case 0: {
        dxfg_symbol_list *list = dxfg_DXFeedSubscription_getSymbols(thread, subscription);

        check("dxfg_DXFeedSubscription_getSymbols", list, observed);

        if (list != nullptr) {
            dxfg_CList_symbol_release(thread, list);
        }

        break;
    }
    case 1: {
        dxfg_v4_symbol_list *list = nullptr;

        if (dxfg_v4_DXFeedSubscription_getSymbols(thread, subscription, &list) != DXFG_EXECUTE_SUCCESSFULLY) {
            observed.fail("dxfg_v4_DXFeedSubscription_getSymbols failed: " + takeExceptionClassName(thread));
        } else {
            check("dxfg_v4_DXFeedSubscription_getSymbols", list, observed);
            dxfg_v4_symbol_list_release(thread, list);
        }

        break;
    }
    case 2: {
        dxfg_symbol_list *list = dxfg_DXFeedSubscription_getDecoratedSymbols(thread, subscription);

        check("dxfg_DXFeedSubscription_getDecoratedSymbols", list, observed);

        if (list != nullptr) {
            dxfg_CList_symbol_release(thread, list);
        }

        break;
    }
    default: {
        dxfg_v4_symbol_list *list = nullptr;

        if (dxfg_v4_DXFeedSubscription_getDecoratedSymbols(thread, subscription, &list) !=
            DXFG_EXECUTE_SUCCESSFULLY) {
            observed.fail("dxfg_v4_DXFeedSubscription_getDecoratedSymbols failed: " + takeExceptionClassName(thread));
        } else {
            check("dxfg_v4_DXFeedSubscription_getDecoratedSymbols", list, observed);
            dxfg_v4_symbol_list_release(thread, list);
        }

        break;
    }
    }
}

// Changes the symbols: in even rounds sets {A, B} and {C, D} in turn, in odd rounds adds one pair and removes the
// other.
bool writeSymbols(graal_isolatethread_t *thread, dxfg_subscription_t *subscription, int round, int call, Symbols &symbols) {
    dxfg_v4_symbol_list *next = call % 2 == 0 ? &symbols.cd : &symbols.ab;
    dxfg_v4_symbol_list *previous = call % 2 == 0 ? &symbols.ab : &symbols.cd;

    if (round % 2 == 0) {
        return dxfg_v4_DXFeedSubscription_setSymbols(thread, subscription, next) == DXFG_EXECUTE_SUCCESSFULLY;
    }

    return dxfg_v4_DXFeedSubscription_addSymbols(thread, subscription, next) == DXFG_EXECUTE_SUCCESSFULLY &&
           dxfg_v4_DXFeedSubscription_removeSymbols(thread, subscription, previous) == DXFG_EXECUTE_SUCCESSFULLY;
}

} // namespace

TEST_CASE("The symbols of a subscription are read while another thread changes them") {
    graal_isolatethread_t *thread = isolate().thread;

    REQUIRE(thread != nullptr);

    dxfg_subscription_t *subscription = dxfg_DXFeedSubscription_new(thread, DXFG_EVENT_QUOTE);

    REQUIRE(subscription != nullptr);

    Symbols symbols{};
    Observed observed{};
    int writeFailures = 0;

    REQUIRE(dxfg_v4_DXFeedSubscription_setSymbols(thread, subscription, &symbols.ab) == DXFG_EXECUTE_SUCCESSFULLY);

    for (int round = 0; round < ROUNDS; ++round) {
        // Both threads start their calls together.
        std::atomic<int> arrived{0};
        auto start = [&arrived] {
            arrived.fetch_add(1);

            while (arrived.load() < 2) {
                std::this_thread::yield();
            }
        };

        Attached writer(isolate().isolate, [&](graal_isolatethread_t *writerThread) {
            start();

            int32_t failures = 0;

            for (int call = 0; call < CALLS; ++call) {
                if (!writeSymbols(writerThread, subscription, round, call, symbols)) {
                    ++failures;
                }
            }

            return failures;
        });
        Attached reader(isolate().isolate, [&](graal_isolatethread_t *readerThread) {
            start();

            for (int call = 0; call < CALLS; ++call) {
                readSymbols(readerThread, subscription, call, observed);
            }

            return 0;
        });

        writeFailures += writer.join();
        CHECK(reader.join() == 0);
    }

    CHECK(writeFailures == 0);

    std::string states{};

    for (const auto &state : observed.states()) {
        states += state.first + " x" + std::to_string(state.second) + " ";
    }

    MESSAGE("The sets of symbols read: " << states);

    const auto failures = observed.failures();

    for (const auto &failure : failures) {
        FAIL_CHECK(failure.c_str());
    }

    CHECK(failures.empty());

    dxfg_JavaObjectHandler_release(thread, &subscription->handler);
}

} // namespace test
} // namespace dxfg
