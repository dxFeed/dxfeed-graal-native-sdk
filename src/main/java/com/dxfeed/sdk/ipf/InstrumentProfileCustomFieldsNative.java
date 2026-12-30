// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import com.dxfeed.ipf.InstrumentProfileCustomFields;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.javac.DxfgCStringListPointer;
import com.dxfeed.sdk.javac.DxfgCStringListPointerPointer;
import java.util.ArrayList;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CCharPointerPointer;
import org.graalvm.nativeimage.c.type.CConst;
import org.graalvm.nativeimage.c.type.CDoublePointer;

/**
 * The entry points of dxfg_v4_ipf.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(IpfDirectives.class)
public final class InstrumentProfileCustomFieldsNative {

    private InstrumentProfileCustomFieldsNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCustomFields_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCustomFields_new(
            final IsolateThread ignoredThread,
            @DxfgOut final DxfgInstrumentProfileCustomFieldsHandlePointer customFields
    ) {
        if (customFields.isNull()) {
            throw new IllegalArgumentException("The `customFields` pointer is null");
        }

        customFields.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toNative(
                new InstrumentProfileCustomFields()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCustomFields_newCopy",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCustomFields_newCopy(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCustomFieldsHandle source,
            @DxfgOut final DxfgInstrumentProfileCustomFieldsHandlePointer customFields
    ) {
        if (customFields.isNull()) {
            throw new IllegalArgumentException("The `customFields` pointer is null");
        }

        //noinspection DataFlowIssue
        customFields.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toNative(
                new InstrumentProfileCustomFields(
                        NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toJava(source))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCustomFields_newWithNamesAndValues",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCustomFields_newWithNamesAndValues(
            final IsolateThread ignoredThread,
            @CConst final DxfgCStringListPointer customFieldsStringList,
            @DxfgOut final DxfgInstrumentProfileCustomFieldsHandlePointer customFields
    ) {
        if (customFields.isNull()) {
            throw new IllegalArgumentException("The `customFields` pointer is null");
        }

        var list = NativeUtils.MAPPER_STRINGS.toJavaList(customFieldsStringList);

        if (list == null || list.isEmpty()) {
            customFields.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toNative(
                    new InstrumentProfileCustomFields()));
        } else {
            customFields.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toNative(
                    new InstrumentProfileCustomFields(list.toArray(new String[0]))));
        }

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCustomFields_getField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCustomFields_getField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCustomFieldsHandle customFields,
            @CConst final CCharPointer name,
            @DxfgOut final CCharPointerPointer result
    ) {
        if (result.isNull()) {
            throw new IllegalArgumentException("The `result` pointer is null");
        }

        //noinspection DataFlowIssue
        result.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toJava(customFields)
                        .getField(NativeUtils.MAPPER_STRING.toJava(name))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCustomFields_setField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCustomFields_setField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCustomFieldsHandle customFields,
            @CConst final CCharPointer name,
            @CConst final CCharPointer value
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toJava(customFields)
                .setField(NativeUtils.MAPPER_STRING.toJava(name), NativeUtils.MAPPER_STRING.toJava(value));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCustomFields_getNumericField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCustomFields_getNumericField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCustomFieldsHandle customFields,
            @CConst final CCharPointer name,
            @DxfgOut final CDoublePointer result
    ) {
        if (result.isNull()) {
            throw new IllegalArgumentException("The `result` pointer is null");
        }

        //noinspection DataFlowIssue
        result.write(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toJava(customFields)
                        .getNumericField(NativeUtils.MAPPER_STRING.toJava(name)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCustomFields_setNumericField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCustomFields_setNumericField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCustomFieldsHandle customFields,
            @CConst final CCharPointer name,
            final double value
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toJava(customFields)
                .setNumericField(NativeUtils.MAPPER_STRING.toJava(name), value);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCustomFields_getDateField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCustomFields_getDateField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCustomFieldsHandle customFields,
            @CConst final CCharPointer name,
            @DxfgOut final CInt32Pointer result
    ) {
        if (result.isNull()) {
            throw new IllegalArgumentException("The `result` pointer is null");
        }

        //noinspection DataFlowIssue
        result.write(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toJava(customFields)
                        .getDateField(NativeUtils.MAPPER_STRING.toJava(name)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCustomFields_setDateField",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCustomFields_setDateField(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCustomFieldsHandle customFields,
            @CConst final CCharPointer name,
            final int value
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toJava(customFields)
                .setDateField(NativeUtils.MAPPER_STRING.toJava(name), value);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCustomFields_getNonEmptyFieldNames",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCustomFields_getNonEmptyFieldNames(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCustomFieldsHandle customFields,
            @DxfgOut final DxfgCStringListPointerPointer targetFieldNames
    ) {
        if (targetFieldNames.isNull()) {
            throw new IllegalArgumentException("The `targetFieldNames` pointer is null");
        }

        var names = new ArrayList<String>();

        //noinspection DataFlowIssue
        var result = NativeUtils.MAPPER_INSTRUMENT_PROFILE_CUSTOM_FIELDS.toJava(customFields)
                .addNonEmptyFieldNames(names);

        targetFieldNames.write(NativeUtils.MAPPER_STRINGS.toNativeList(names));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
