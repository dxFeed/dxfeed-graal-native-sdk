// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import com.dxfeed.ipf.InstrumentProfile;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import java.util.ArrayList;
import java.util.List;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CDoublePointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_ipf.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(IpfDirectives.class)
public final class InstrumentProfileNative {

    private InstrumentProfileNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_new(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer instrumentProfile
    ) {
        if (instrumentProfile.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfile` pointer is null");
        }

        instrumentProfile.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toNative(new InstrumentProfile()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_newCopy",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_newCopy(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer instrumentProfile
    ) {
        if (instrumentProfile.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfile` pointer is null");
        }

        instrumentProfile.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toNative(
                new InstrumentProfile(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getType",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getType(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer type
    ) {
        if (type.isNull()) {
            throw new IllegalArgumentException("The `type` pointer is null");
        }

        type.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getType()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setType",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setType(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setType(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getSymbol(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer symbol
    ) {
        if (symbol.isNull()) {
            throw new IllegalArgumentException("The `symbol` pointer is null");
        }

        symbol.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getSymbol()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setSymbol(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setSymbol(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getDescription",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getDescription(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer description
    ) {
        if (description.isNull()) {
            throw new IllegalArgumentException("The `description` pointer is null");
        }

        description.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getDescription()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setDescription",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setDescription(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setDescription(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getLocalSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getLocalSymbol(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer localSymbol
    ) {
        if (localSymbol.isNull()) {
            throw new IllegalArgumentException("The `localSymbol` pointer is null");
        }

        localSymbol.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getLocalSymbol()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setLocalSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setLocalSymbol(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setLocalSymbol(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getLocalDescription",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getLocalDescription(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer localDescription
    ) {
        if (localDescription.isNull()) {
            throw new IllegalArgumentException("The `localDescription` pointer is null");
        }

        localDescription.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getLocalDescription()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setLocalDescription",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setLocalDescription(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setLocalDescription(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getCountry",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getCountry(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer country
    ) {
        if (country.isNull()) {
            throw new IllegalArgumentException("The `country` pointer is null");
        }

        country.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getCountry()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setCountry",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setCountry(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setCountry(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getOPOL",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getOPOL(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer opol
    ) {
        if (opol.isNull()) {
            throw new IllegalArgumentException("The `opol` pointer is null");
        }

        opol.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getOPOL()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setOPOL",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setOPOL(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setOPOL(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getExchangeData",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getExchangeData(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer exchangeData
    ) {
        if (exchangeData.isNull()) {
            throw new IllegalArgumentException("The `exchangeData` pointer is null");
        }

        exchangeData.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getExchangeData()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setExchangeData",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setExchangeData(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setExchangeData(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getExchanges",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getExchanges(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer exchanges
    ) {
        if (exchanges.isNull()) {
            throw new IllegalArgumentException("The `exchanges` pointer is null");
        }

        exchanges.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getExchanges()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setExchanges",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setExchanges(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setExchanges(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getCurrency",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getCurrency(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer currency
    ) {
        if (currency.isNull()) {
            throw new IllegalArgumentException("The `currency` pointer is null");
        }

        currency.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getCurrency()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setCurrency",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setCurrency(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setCurrency(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getBaseCurrency",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getBaseCurrency(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer baseCurrency
    ) {
        if (baseCurrency.isNull()) {
            throw new IllegalArgumentException("The `baseCurrency` pointer is null");
        }

        baseCurrency.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getBaseCurrency()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setBaseCurrency",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setBaseCurrency(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setBaseCurrency(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getCFI",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getCFI(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer cfi
    ) {
        if (cfi.isNull()) {
            throw new IllegalArgumentException("The `cfi` pointer is null");
        }

        cfi.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getCFI()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setCFI",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setCFI(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setCFI(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getISIN",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getISIN(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer isin
    ) {
        if (isin.isNull()) {
            throw new IllegalArgumentException("The `isin` pointer is null");
        }

        isin.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getISIN()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setISIN",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setISIN(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setISIN(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getSEDOL",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getSEDOL(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer sedol
    ) {
        if (sedol.isNull()) {
            throw new IllegalArgumentException("The `sedol` pointer is null");
        }

        sedol.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getSEDOL()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setSEDOL",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setSEDOL(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setSEDOL(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getCUSIP",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getCUSIP(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer cusip
    ) {
        if (cusip.isNull()) {
            throw new IllegalArgumentException("The `cusip` pointer is null");
        }

        cusip.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getCUSIP()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setCUSIP",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setCUSIP(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setCUSIP(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getICB",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getICB(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final CInt32Pointer icb
    ) {
        if (icb.isNull()) {
            throw new IllegalArgumentException("The `icb` pointer is null");
        }

        icb.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getICB());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setICB",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setICB(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final int value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setICB(value);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getSIC",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getSIC(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final CInt32Pointer sic
    ) {
        if (sic.isNull()) {
            throw new IllegalArgumentException("The `sic` pointer is null");
        }

        sic.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getSIC());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setSIC",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setSIC(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final int value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setSIC(value);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getMultiplier",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getMultiplier(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final CDoublePointer multiplier
    ) {
        if (multiplier.isNull()) {
            throw new IllegalArgumentException("The `multiplier` pointer is null");
        }

        multiplier.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getMultiplier());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setMultiplier",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setMultiplier(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final double value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setMultiplier(value);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getProduct",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getProduct(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer product
    ) {
        if (product.isNull()) {
            throw new IllegalArgumentException("The `product` pointer is null");
        }

        product.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getProduct()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setProduct",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setProduct(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setProduct(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getUnderlying",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getUnderlying(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer underlying
    ) {
        if (underlying.isNull()) {
            throw new IllegalArgumentException("The `underlying` pointer is null");
        }

        underlying.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getUnderlying()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setUnderlying",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setUnderlying(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setUnderlying(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getSPC",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getSPC(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final CDoublePointer spc
    ) {
        if (spc.isNull()) {
            throw new IllegalArgumentException("The `spc` pointer is null");
        }

        spc.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getSPC());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setSPC",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setSPC(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final double value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setSPC(value);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getAdditionalUnderlyings",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getAdditionalUnderlyings(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer additionalUnderlyings
    ) {
        if (additionalUnderlyings.isNull()) {
            throw new IllegalArgumentException("The `additionalUnderlyings` pointer is null");
        }

        additionalUnderlyings.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getAdditionalUnderlyings()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setAdditionalUnderlyings",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setAdditionalUnderlyings(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip)
                .setAdditionalUnderlyings(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getMMY",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getMMY(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer mmy
    ) {
        if (mmy.isNull()) {
            throw new IllegalArgumentException("The `mmy` pointer is null");
        }

        mmy.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getMMY()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setMMY",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setMMY(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setMMY(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getExpiration",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getExpiration(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final CInt32Pointer expiration
    ) {
        if (expiration.isNull()) {
            throw new IllegalArgumentException("The `expiration` pointer is null");
        }

        expiration.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getExpiration());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setExpiration",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setExpiration(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final int value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setExpiration(value);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getLastTrade",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getLastTrade(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final CInt32Pointer lastTrade
    ) {
        if (lastTrade.isNull()) {
            throw new IllegalArgumentException("The `lastTrade` pointer is null");
        }

        lastTrade.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getLastTrade());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setLastTrade",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setLastTrade(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final int value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setLastTrade(value);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getStrike",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getStrike(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final CDoublePointer strike
    ) {
        if (strike.isNull()) {
            throw new IllegalArgumentException("The `strike` pointer is null");
        }

        strike.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getStrike());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setStrike",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setStrike(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final double value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setStrike(value);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getOptionType",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getOptionType(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer optionType
    ) {
        if (optionType.isNull()) {
            throw new IllegalArgumentException("The `optionType` pointer is null");
        }

        optionType.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getOptionType()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setOptionType",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setOptionType(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setOptionType(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getExpirationStyle",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getExpirationStyle(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer expirationStyle
    ) {
        if (expirationStyle.isNull()) {
            throw new IllegalArgumentException("The `expirationStyle` pointer is null");
        }

        expirationStyle.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getExpirationStyle()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setExpirationStyle",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setExpirationStyle(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setExpirationStyle(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getSettlementStyle",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getSettlementStyle(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer settlementStyle
    ) {
        if (settlementStyle.isNull()) {
            throw new IllegalArgumentException("The `settlementStyle` pointer is null");
        }

        settlementStyle.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getSettlementStyle()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setSettlementStyle",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setSettlementStyle(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setSettlementStyle(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getPriceIncrements",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getPriceIncrements(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer priceIncrements
    ) {
        if (priceIncrements.isNull()) {
            throw new IllegalArgumentException("The `priceIncrements` pointer is null");
        }

        priceIncrements.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getPriceIncrements()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setPriceIncrements",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setPriceIncrements(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setPriceIncrements(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getTradingHours",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getTradingHours(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer tradingHours
    ) {
        if (tradingHours.isNull()) {
            throw new IllegalArgumentException("The `tradingHours` pointer is null");
        }

        tradingHours.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getTradingHours()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setTradingHours",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setTradingHours(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setTradingHours(NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer name,
            @DxfgOut final WordPointer field
    ) {
        if (field.isNull()) {
            throw new IllegalArgumentException("The `field` pointer is null");
        }

        field.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getField(NativeUtils.MAPPER_STRING.toJava(name))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer name,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setField(
                NativeUtils.MAPPER_STRING.toJava(name),
                NativeUtils.MAPPER_STRING.toJava(value)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getNumericField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getNumericField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer name,
            @DxfgOut final CDoublePointer numericField
    ) {
        if (numericField.isNull()) {
            throw new IllegalArgumentException("The `numericField` pointer is null");
        }

        numericField.write(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip)
                        .getNumericField(NativeUtils.MAPPER_STRING.toJava(name)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setNumericField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setNumericField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer name,
            final double value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setNumericField(
                NativeUtils.MAPPER_STRING.toJava(name),
                value
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getDateField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getDateField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer name,
            @DxfgOut final CInt32Pointer dateField
    ) {
        if (dateField.isNull()) {
            throw new IllegalArgumentException("The `dateField` pointer is null");
        }

        dateField.write(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).getDateField(NativeUtils.MAPPER_STRING.toJava(name)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_setDateField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_setDateField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            final CCharPointer name,
            final int value
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).setDateField(
                NativeUtils.MAPPER_STRING.toJava(name),
                value
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_getNonEmptyCustomFieldNames",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_getNonEmptyCustomFieldNames(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile ip,
            @DxfgOut final WordPointer stringList
    ) {
        if (stringList.isNull()) {
            throw new IllegalArgumentException("The `stringList` pointer is null");
        }

        List<String> fieldNames = new ArrayList<>();
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(ip).addNonEmptyCustomFieldNames(fieldNames);

        stringList.write(NativeUtils.MAPPER_STRINGS.toNativeList(fieldNames));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfile_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfile_release(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile dxfgInstrumentProfile
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE.release(dxfgInstrumentProfile);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
