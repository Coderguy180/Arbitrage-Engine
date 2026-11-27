#pragma once
// In-memory option chain: underlying -> expiry -> {future, strike -> {CE, PE}}.

#include <map>
#include <optional>
#include <string>
#include <utility>

#include "arb/types.hpp"

namespace arb {

struct StrikeRow {
    std::optional<Quote> ce;
    std::optional<Quote> pe;
};

struct ExpiryChain {
    std::string underlying;
    std::string expiry;
    std::optional<Quote> fut;
    std::map<Paise, StrikeRow> strikes;
};

class ChainStore {
public:
    // Store the latest quote for the tick's instrument; returns its expiry chain.
    ExpiryChain& apply(const Tick& t) {
        auto& ch = chains_[{t.underlying, t.expiry}];
        if (ch.underlying.empty()) {
            ch.underlying = t.underlying;
            ch.expiry = t.expiry;
        }
        switch (t.type) {
            case InstType::FUT: ch.fut = t.quote; break;
            case InstType::CE:  ch.strikes[t.strike].ce = t.quote; break;
            case InstType::PE:  ch.strikes[t.strike].pe = t.quote; break;
        }
        return ch;
    }

    std::size_t size() const { return chains_.size(); }

private:
    std::map<std::pair<std::string, std::string>, ExpiryChain> chains_;
};

}  // namespace arb
