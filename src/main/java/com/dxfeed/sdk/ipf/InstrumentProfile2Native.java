// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CConst;

/**
 * The entry points of dxfg_v4_ipf.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(IpfDirectives.class)
public final class InstrumentProfile2Native {

    private InstrumentProfile2Native() {
    }

    @CEntryPoint(
            name = "dxfg_v4_instrument_profile_data_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_instrument_profile_data_release(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile2Pointer instrumentProfile
    ) {
        if (instrumentProfile.isNonNull()) {
            NativeUtils.MAPPER_INSTRUMENT_PROFILE_2.release(instrumentProfile);
        }

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_instrument_profile_data_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_instrument_profile_data_list_release(
            final IsolateThread ignoredThread,
            @CConst final DxfgInstrumentProfile2ListPointer instrumentProfiles
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILES_2.release(instrumentProfiles);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
