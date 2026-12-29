// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "Common.hpp"

#include <dxfg_api.h>

#include "CommandsContext.hpp"
#include "CommandsRegistry.hpp"

#include <chrono>
#include <cstdio>
#include <deque>
#include <functional>
#include <future>
#include <string>
#include <vector>

namespace dxfg {

inline std::size_t getHash(graal_isolatethread_t *isolateThread, dxfg_instrument_profile_t *profile) {
    std::size_t result = 0;

    const char *type{};
    const char *symbol{};
    const char *description{};
    const char *local_symbol{};
    const char *local_description{};
    const char *country{};
    const char *opol{};
    const char *exchange_data{};
    const char *exchanges{};
    const char *currency{};
    const char *base_currency{};
    const char *cfi{};
    const char *isin{};
    const char *sedol{};
    const char *cusip{};
    int32_t icb{};
    int32_t sic{};
    double multiplier{};
    const char *product{};
    const char *underlying{};
    double spc{};
    const char *additional_underlyings{};
    const char *mmy{};
    int32_t expiration{};
    int32_t last_trade{};
    double strike{};
    const char *option_type{};
    const char *expiration_style{};
    const char *settlement_style{};
    const char *price_increments{};
    const char *trading_hours{};

    dxfg_v4_InstrumentProfile_getType(isolateThread, profile, &type);
    dxfg_v4_InstrumentProfile_getSymbol(isolateThread, profile, &symbol);
    dxfg_v4_InstrumentProfile_getDescription(isolateThread, profile, &description);
    dxfg_v4_InstrumentProfile_getLocalSymbol(isolateThread, profile, &local_symbol);
    dxfg_v4_InstrumentProfile_getLocalDescription(isolateThread, profile, &local_description);
    dxfg_v4_InstrumentProfile_getCountry(isolateThread, profile, &country);
    dxfg_v4_InstrumentProfile_getOPOL(isolateThread, profile, &opol);
    dxfg_v4_InstrumentProfile_getExchangeData(isolateThread, profile, &exchange_data);
    dxfg_v4_InstrumentProfile_getExchanges(isolateThread, profile, &exchanges);
    dxfg_v4_InstrumentProfile_getCurrency(isolateThread, profile, &currency);
    dxfg_v4_InstrumentProfile_getBaseCurrency(isolateThread, profile, &base_currency);
    dxfg_v4_InstrumentProfile_getCFI(isolateThread, profile, &cfi);
    dxfg_v4_InstrumentProfile_getISIN(isolateThread, profile, &isin);
    dxfg_v4_InstrumentProfile_getSEDOL(isolateThread, profile, &sedol);
    dxfg_v4_InstrumentProfile_getCUSIP(isolateThread, profile, &cusip);
    dxfg_v4_InstrumentProfile_getICB(isolateThread, profile, &icb);
    dxfg_v4_InstrumentProfile_getSIC(isolateThread, profile, &sic);
    dxfg_v4_InstrumentProfile_getMultiplier(isolateThread, profile, &multiplier);
    dxfg_v4_InstrumentProfile_getProduct(isolateThread, profile, &product);
    dxfg_v4_InstrumentProfile_getUnderlying(isolateThread, profile, &underlying);
    dxfg_v4_InstrumentProfile_getSPC(isolateThread, profile, &spc);
    dxfg_v4_InstrumentProfile_getAdditionalUnderlyings(isolateThread, profile, &additional_underlyings);
    dxfg_v4_InstrumentProfile_getMMY(isolateThread, profile, &mmy);
    dxfg_v4_InstrumentProfile_getExpiration(isolateThread, profile, &expiration);
    dxfg_v4_InstrumentProfile_getLastTrade(isolateThread, profile, &last_trade);
    dxfg_v4_InstrumentProfile_getStrike(isolateThread, profile, &strike);
    dxfg_v4_InstrumentProfile_getOptionType(isolateThread, profile, &option_type);
    dxfg_v4_InstrumentProfile_getExpirationStyle(isolateThread, profile, &expiration_style);
    dxfg_v4_InstrumentProfile_getSettlementStyle(isolateThread, profile, &settlement_style);
    dxfg_v4_InstrumentProfile_getPriceIncrements(isolateThread, profile, &price_increments);
    dxfg_v4_InstrumentProfile_getTradingHours(isolateThread, profile, &trading_hours);

    hashCombine(result, type);
    hashCombine(result, symbol);
    hashCombine(result, description);
    hashCombine(result, local_symbol);
    hashCombine(result, local_description);
    hashCombine(result, country);
    hashCombine(result, opol);
    hashCombine(result, exchange_data);
    hashCombine(result, exchanges);
    hashCombine(result, currency);
    hashCombine(result, base_currency);
    hashCombine(result, cfi);
    hashCombine(result, isin);
    hashCombine(result, sedol);
    hashCombine(result, cusip);
    hashCombine(result, icb);
    hashCombine(result, sic);
    hashCombine(result, multiplier);
    hashCombine(result, product);
    hashCombine(result, underlying);
    hashCombine(result, spc);
    hashCombine(result, additional_underlyings);
    hashCombine(result, mmy);
    hashCombine(result, expiration);
    hashCombine(result, last_trade);
    hashCombine(result, strike);
    hashCombine(result, option_type);
    hashCombine(result, expiration_style);
    hashCombine(result, settlement_style);
    hashCombine(result, price_increments);
    hashCombine(result, trading_hours);

    dxfg_v4_String_release(isolateThread, trading_hours);
    dxfg_v4_String_release(isolateThread, price_increments);
    dxfg_v4_String_release(isolateThread, settlement_style);
    dxfg_v4_String_release(isolateThread, expiration_style);
    dxfg_v4_String_release(isolateThread, option_type);
    dxfg_v4_String_release(isolateThread, mmy);
    dxfg_v4_String_release(isolateThread, additional_underlyings);
    dxfg_v4_String_release(isolateThread, underlying);
    dxfg_v4_String_release(isolateThread, product);
    dxfg_v4_String_release(isolateThread, cusip);
    dxfg_v4_String_release(isolateThread, sedol);
    dxfg_v4_String_release(isolateThread, isin);
    dxfg_v4_String_release(isolateThread, cfi);
    dxfg_v4_String_release(isolateThread, base_currency);
    dxfg_v4_String_release(isolateThread, currency);
    dxfg_v4_String_release(isolateThread, exchanges);
    dxfg_v4_String_release(isolateThread, exchange_data);
    dxfg_v4_String_release(isolateThread, opol);
    dxfg_v4_String_release(isolateThread, country);
    dxfg_v4_String_release(isolateThread, local_description);
    dxfg_v4_String_release(isolateThread, local_symbol);
    dxfg_v4_String_release(isolateThread, description);
    dxfg_v4_String_release(isolateThread, symbol);
    dxfg_v4_String_release(isolateThread, type);

    return result;
}

inline std::size_t getHash(const dxfg_instrument_profile2_t &profile) {
    std::size_t result = 0;

    hashCombine(result, profile.type);
    hashCombine(result, profile.symbol);
    hashCombine(result, profile.description);
    hashCombine(result, profile.local_symbol);
    hashCombine(result, profile.local_description);
    hashCombine(result, profile.country);
    hashCombine(result, profile.opol);
    hashCombine(result, profile.exchange_data);
    hashCombine(result, profile.exchanges);
    hashCombine(result, profile.currency);
    hashCombine(result, profile.base_currency);
    hashCombine(result, profile.cfi);
    hashCombine(result, profile.isin);
    hashCombine(result, profile.sedol);
    hashCombine(result, profile.cusip);
    hashCombine(result, profile.icb);
    hashCombine(result, profile.sic);
    hashCombine(result, profile.multiplier);
    hashCombine(result, profile.product);
    hashCombine(result, profile.underlying);
    hashCombine(result, profile.spc);
    hashCombine(result, profile.additional_underlyings);
    hashCombine(result, profile.mmy);
    hashCombine(result, profile.expiration);
    hashCombine(result, profile.last_trade);
    hashCombine(result, profile.strike);
    hashCombine(result, profile.option_type);
    hashCombine(result, profile.expiration_style);
    hashCombine(result, profile.settlement_style);
    hashCombine(result, profile.price_increments);
    hashCombine(result, profile.trading_hours);
    hashCombine(result, profile.instrument_profile_custom_fields_hash);

    return result;
}

inline Command instrumentProfileReaderBench{
    "InstrumentProfileReaderBench",
    {"ipf"},
    "",
    "ipf [<properties>] <version> <pathToIpf>",
    {"ipf 1 ./options.ipf", "ipf 2 ./options.ipf"},
    [](const Command & /*self*/, graal_isolatethread_t *isolateThread, const std::vector<std::string> &args,
       const dxfg::CommandsContext &) {
        using namespace std::chrono_literals;

        puts("== InstrumentProfileReaderBench ==");

        if (args.size() >= 2) {
            dxfg_instrument_profile_reader_t *reader{};
            dxfg_v4_InstrumentProfileReader_new(isolateThread, &reader);

            if (reader == nullptr) {
                getException(isolateThread);

                return;
            }

            StopWatch stopWatch{};

            if (args[0] == "1") {
                stopWatch.start();
                dxfg_instrument_profile_list *profileList{};
                dxfg_v4_InstrumentProfileReader_readFromFileAsHandles(isolateThread, reader, args[1].c_str(),
                                                                      &profileList);
                stopWatch.stop();

                if (profileList == nullptr) {
                    getException(isolateThread);
                    dxfg_v4_JavaObjectHandler_release(isolateThread, &reader->handler);

                    return;
                }

                printf("IPF loading in %lldms\n", stopWatch.elapsed().count());
                printf("Instrument count: %d\n", profileList->size);

                for (int t = 0; t < 15; ++t) {
                    printf("Rehashing...\n");
                    stopWatch.restart();

                    std::size_t hash = 0;
                    for (std::int32_t i = 0; i < profileList->size; i++) {
                        hashCombine(hash, getHash(isolateThread, profileList->elements[i]));
                    }

                    stopWatch.stop();
                    printf("hash = %zu\n", hash);
                    printf("elapsed = %lldms\n", stopWatch.elapsed().count());
                }

                dxfg_v4_instrument_profile_list_release(isolateThread, profileList);

            } else if (args[0] == "2") {
                dxfg_v4_instrument_profile_data_list *profiles{};

                stopWatch.start();
                auto r =
                    dxfg_v4_InstrumentProfileReader_readFromFile(isolateThread, reader, args[1].c_str(), &profiles);
                stopWatch.stop();

                if (r == DXFG_EXECUTE_SUCCESSFULLY) {
                    printf("IPF loading in %lldms\n", stopWatch.elapsed().count());
                    printf("Instrument count: %d\n", profiles->size);

                    for (int t = 0; t < 15; ++t) {
                        printf("Rehashing...\n");
                        stopWatch.restart();

                        std::size_t hash = 0;
                        for (std::int32_t i = 0; i < profiles->size; i++) {
                            hashCombine(hash, getHash(*profiles->elements[i]));
                        }

                        stopWatch.stop();
                        printf("hash = %zu\n", hash);
                        printf("elapsed = %lldms\n", stopWatch.elapsed().count());
                    }

                    dxfg_v4_instrument_profile_data_list_release(isolateThread, profiles);
                }
            }

            dxfg_v4_JavaObjectHandler_release(isolateThread, &reader->handler);
        }
    }};
} // namespace dxfg