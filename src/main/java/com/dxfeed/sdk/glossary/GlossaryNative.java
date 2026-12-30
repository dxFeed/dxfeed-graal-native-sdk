// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.glossary;

import com.dxfeed.glossary.AdditionalUnderlyings;
import com.dxfeed.glossary.CFI;
import com.dxfeed.glossary.PriceIncrements;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt16Pointer;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.common.DxfgStringToDoubleMapEntryPointer;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.javac.DxfgRoundingMode;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Map;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.UnmanagedMemory;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.struct.SizeOf;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CCharPointerPointer;
import org.graalvm.nativeimage.c.type.CConst;
import org.graalvm.nativeimage.c.type.CDoublePointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_glossary.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(GlossaryDirectives.class)
public final class GlossaryNative {

    private GlossaryNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_AdditionalUnderlyings_EMPTY",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AdditionalUnderlyings_EMPTY(
            final IsolateThread ignoredThread,
            @DxfgOut final DxfgAdditionalUnderlyingsHandlePointer emptyAdditionalUnderlyings
    ) {
        if (emptyAdditionalUnderlyings.isNull()) {
            throw new IllegalArgumentException("The `emptyAdditionalUnderlyings` pointer is null");
        }

        emptyAdditionalUnderlyings.write(
                NativeUtils.MAPPER_ADDITIONAL_UNDERLYINGS.toNative(AdditionalUnderlyings.EMPTY));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AdditionalUnderlyings_valueOf",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AdditionalUnderlyings_valueOf(
            final IsolateThread ignoredThread,
            @CConst final CCharPointer text,
            @DxfgOut final DxfgAdditionalUnderlyingsHandlePointer additionalUnderlyings
    ) {
        if (additionalUnderlyings.isNull()) {
            throw new IllegalArgumentException("The `additionalUnderlyings` pointer is null");
        }

        additionalUnderlyings.write(NativeUtils.MAPPER_ADDITIONAL_UNDERLYINGS.toNative(
                AdditionalUnderlyings.valueOf(NativeUtils.MAPPER_STRING.toJava(text))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AdditionalUnderlyings_valueOfMap",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AdditionalUnderlyings_valueOfMap(
            final IsolateThread ignoredThread,
            @CConst final DxfgStringToDoubleMapEntryList map,
            @DxfgOut final DxfgAdditionalUnderlyingsHandlePointer additionalUnderlyings
    ) {
        if (additionalUnderlyings.isNull()) {
            throw new IllegalArgumentException("The `additionalUnderlyings` pointer is null");
        }

        final int size = map.isNull() ? 0 : Math.max(0, map.getSize());

        if (size > 0 && map.getElements().isNull()) {
            throw new IllegalArgumentException("The `map` list of size " + size + " has a null elements pointer");
        }

        final Map<String, Double> javaMap = new HashMap<>();

        for (int i = 0; i < size; i++) {
            final DxfgStringToDoubleMapEntryPointer entry = map.getElements().addressOf(i);

            javaMap.put(NativeUtils.MAPPER_STRING.toJava(entry.getKey()), entry.getValue());
        }

        additionalUnderlyings.write(
                NativeUtils.MAPPER_ADDITIONAL_UNDERLYINGS.toNative(AdditionalUnderlyings.valueOf(javaMap)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AdditionalUnderlyings_getSPCFromText",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AdditionalUnderlyings_getSPCFromText(
            final IsolateThread ignoredThread,
            @CConst final CCharPointer text,
            @CConst final CCharPointer symbol,
            @DxfgOut final CDoublePointer spc
    ) {
        if (spc.isNull()) {
            throw new IllegalArgumentException("The `spc` pointer is null");
        }

        double result = 0;

        if (text.isNonNull() && symbol.isNonNull()) {
            result = AdditionalUnderlyings.getSPC(NativeUtils.MAPPER_STRING.toJava(text),
                    NativeUtils.MAPPER_STRING.toJava(symbol));
        }

        spc.write(result);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AdditionalUnderlyings_getText",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AdditionalUnderlyings_getText(
            final IsolateThread ignoredThread,
            final DxfgAdditionalUnderlyingsHandle additionalUnderlyings,
            @DxfgOut final CCharPointerPointer text
    ) {
        if (text.isNull()) {
            throw new IllegalArgumentException("The `text` pointer is null");
        }

        //noinspection DataFlowIssue
        text.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_ADDITIONAL_UNDERLYINGS.toJava(additionalUnderlyings).getText()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AdditionalUnderlyings_getMap",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AdditionalUnderlyings_getMap(
            final IsolateThread ignoredThread,
            final DxfgAdditionalUnderlyingsHandle additionalUnderlyings,
            @DxfgOut final WordPointer map
    ) {
        if (map.isNull()) {
            throw new IllegalArgumentException("The `map` pointer is null");
        }

        //noinspection DataFlowIssue
        final Map<String, Double> javaMap = NativeUtils.MAPPER_ADDITIONAL_UNDERLYINGS.toJava(additionalUnderlyings)
                .getMap();
        final DxfgStringToDoubleMapEntryList list = UnmanagedMemory.calloc(
                SizeOf.get(DxfgStringToDoubleMapEntryList.class));
        final DxfgStringToDoubleMapEntryPointer elements = UnmanagedMemory.calloc(
                javaMap.size() * SizeOf.get(DxfgStringToDoubleMapEntryPointer.class));
        int size = 0;

        for (final Map.Entry<String, Double> javaEntry : javaMap.entrySet()) {
            final DxfgStringToDoubleMapEntryPointer entry = elements.addressOf(size++);

            entry.setKey(NativeUtils.MAPPER_STRING.toNative(javaEntry.getKey()));
            entry.setValue(javaEntry.getValue());
        }

        list.setElements(elements);
        list.setSize(size);
        map.write(list);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AdditionalUnderlyings_getSPC",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AdditionalUnderlyings_getSPC(
            final IsolateThread ignoredThread,
            final DxfgAdditionalUnderlyingsHandle additionalUnderlyings,
            @CConst final CCharPointer symbol,
            @DxfgOut final CDoublePointer spc
    ) {
        if (spc.isNull()) {
            throw new IllegalArgumentException("The `spc` pointer is null");
        }

        //noinspection DataFlowIssue
        spc.write(NativeUtils.MAPPER_ADDITIONAL_UNDERLYINGS.toJava(additionalUnderlyings)
                .getSPC(NativeUtils.MAPPER_STRING.toJava(symbol)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_EMPTY",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_EMPTY(
            final IsolateThread ignoredThread,
            @DxfgOut final DxfgCFIHandlePointer emptyCfi
    ) {
        if (emptyCfi.isNull()) {
            throw new IllegalArgumentException("The `emptyCfi` pointer is null");
        }

        emptyCfi.write(NativeUtils.MAPPER_CFI.toNative(CFI.EMPTY));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_valueOf",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_valueOf(
            final IsolateThread ignoredThread,
            @CConst final CCharPointer code,
            @DxfgOut final DxfgCFIHandlePointer cfi
    ) {
        if (cfi.isNull()) {
            throw new IllegalArgumentException("The `cfi` pointer is null");
        }

        cfi.write(NativeUtils.MAPPER_CFI.toNative(CFI.valueOf(NativeUtils.MAPPER_STRING.toJava(code))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_valueOfIntCode",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_valueOfIntCode(
            final IsolateThread ignoredThread,
            final int intCode,
            @DxfgOut final DxfgCFIHandlePointer cfi
    ) {
        if (cfi.isNull()) {
            throw new IllegalArgumentException("The `cfi` pointer is null");
        }

        cfi.write(NativeUtils.MAPPER_CFI.toNative(CFI.valueOf(intCode)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_getCode",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_getCode(
            final IsolateThread ignoredThread,
            final DxfgCFIHandle cfi,
            @DxfgOut final CCharPointerPointer code
    ) {
        if (code.isNull()) {
            throw new IllegalArgumentException("The `code` pointer is null");
        }

        //noinspection DataFlowIssue
        code.write(NativeUtils.MAPPER_STRING.toNative(NativeUtils.MAPPER_CFI.toJava(cfi).getCode()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_getIntCode",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_getIntCode(
            final IsolateThread ignoredThread,
            final DxfgCFIHandle cfi,
            @DxfgOut final CInt32Pointer intCode
    ) {
        if (intCode.isNull()) {
            throw new IllegalArgumentException("The `intCode` pointer is null");
        }

        //noinspection DataFlowIssue
        intCode.write(NativeUtils.MAPPER_CFI.toJava(cfi).getIntCode());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_getCategory",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_getCategory(
            final IsolateThread ignoredThread,
            final DxfgCFIHandle cfi,
            @DxfgOut final CInt16Pointer category
    ) {
        if (category.isNull()) {
            throw new IllegalArgumentException("The `category` pointer is null");
        }

        //noinspection DataFlowIssue
        category.write(NativeUtils.MAPPER_CFI.toJava(cfi).getCategory());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_getGroup",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_getGroup(
            final IsolateThread ignoredThread,
            final DxfgCFIHandle cfi,
            @DxfgOut final CInt16Pointer group
    ) {
        if (group.isNull()) {
            throw new IllegalArgumentException("The `group` pointer is null");
        }

        //noinspection DataFlowIssue
        group.write(NativeUtils.MAPPER_CFI.toJava(cfi).getGroup());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_isEquity",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_isEquity(
            final IsolateThread ignoredThread,
            final DxfgCFIHandle cfi,
            @DxfgOut final CInt32Pointer isEquity
    ) {
        if (isEquity.isNull()) {
            throw new IllegalArgumentException("The `isEquity` pointer is null");
        }

        //noinspection DataFlowIssue
        isEquity.write(NativeUtils.MAPPER_CFI.toJava(cfi).isEquity() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_isDebtInstrument",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_isDebtInstrument(
            final IsolateThread ignoredThread,
            final DxfgCFIHandle cfi,
            @DxfgOut final CInt32Pointer isDebtInstrument
    ) {
        if (isDebtInstrument.isNull()) {
            throw new IllegalArgumentException("The `isDebtInstrument` pointer is null");
        }

        //noinspection DataFlowIssue
        isDebtInstrument.write(NativeUtils.MAPPER_CFI.toJava(cfi).isDebtInstrument() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_isEntitlement",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_isEntitlement(
            final IsolateThread ignoredThread,
            final DxfgCFIHandle cfi,
            @DxfgOut final CInt32Pointer isEntitlement
    ) {
        if (isEntitlement.isNull()) {
            throw new IllegalArgumentException("The `isEntitlement` pointer is null");
        }

        //noinspection DataFlowIssue
        isEntitlement.write(NativeUtils.MAPPER_CFI.toJava(cfi).isEntitlement() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_isOption",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_isOption(
            final IsolateThread ignoredThread,
            final DxfgCFIHandle cfi,
            @DxfgOut final CInt32Pointer isOption
    ) {
        if (isOption.isNull()) {
            throw new IllegalArgumentException("The `isOption` pointer is null");
        }

        //noinspection DataFlowIssue
        isOption.write(NativeUtils.MAPPER_CFI.toJava(cfi).isOption() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_isFuture",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_isFuture(
            final IsolateThread ignoredThread,
            final DxfgCFIHandle cfi,
            @DxfgOut final CInt32Pointer isFuture
    ) {
        if (isFuture.isNull()) {
            throw new IllegalArgumentException("The `isFuture` pointer is null");
        }

        //noinspection DataFlowIssue
        isFuture.write(NativeUtils.MAPPER_CFI.toJava(cfi).isFuture() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_isOther",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_isOther(
            final IsolateThread ignoredThread,
            final DxfgCFIHandle cfi,
            @DxfgOut final CInt32Pointer isOther
    ) {
        if (isOther.isNull()) {
            throw new IllegalArgumentException("The `isOther` pointer is null");
        }

        //noinspection DataFlowIssue
        isOther.write(NativeUtils.MAPPER_CFI.toJava(cfi).isOther() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_decipher",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_decipher(
            final IsolateThread thread,
            final DxfgCFIHandle cfi,
            @DxfgOut final WordPointer values
    ) {
        if (values.isNull()) {
            throw new IllegalArgumentException("The `values` pointer is null");
        }

        // The list holds a pointer to a handle of each value.
        //noinspection DataFlowIssue
        values.write(NativeUtils.MAPPER_CFI_VALUES.toNativeList(
                Arrays.asList(NativeUtils.MAPPER_CFI.toJava(cfi).decipher())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_describe",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_describe(
            final IsolateThread ignoredThread,
            final DxfgCFIHandle cfi,
            @DxfgOut final CCharPointerPointer description
    ) {
        if (description.isNull()) {
            throw new IllegalArgumentException("The `description` pointer is null");
        }

        //noinspection DataFlowIssue
        description.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_CFI.toJava(cfi).describe()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_Attribute_getName",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_Attribute_getName(
            final IsolateThread ignoredThread,
            final DxfgCFIAttributeHandle cfiAttribute,
            @DxfgOut final CCharPointerPointer name
    ) {
        if (name.isNull()) {
            throw new IllegalArgumentException("The `name` pointer is null");
        }

        //noinspection DataFlowIssue
        name.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_CFI_ATTRIBUTE.toJava(cfiAttribute).getName()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_Attribute_getDescription",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_Attribute_getDescription(
            final IsolateThread ignoredThread,
            final DxfgCFIAttributeHandle cfiAttribute,
            @DxfgOut final CCharPointerPointer description
    ) {
        if (description.isNull()) {
            throw new IllegalArgumentException("The `description` pointer is null");
        }

        //noinspection DataFlowIssue
        description.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_CFI_ATTRIBUTE.toJava(cfiAttribute).getDescription()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_Attribute_getValues",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_Attribute_getValues(
            final IsolateThread thread,
            final DxfgCFIAttributeHandle cfiAttribute,
            @DxfgOut final WordPointer values
    ) {
        if (values.isNull()) {
            throw new IllegalArgumentException("The `values` pointer is null");
        }

        // The list holds a pointer to a handle of each value.
        //noinspection DataFlowIssue
        values.write(NativeUtils.MAPPER_CFI_VALUES.toNativeList(
                Arrays.asList(NativeUtils.MAPPER_CFI_ATTRIBUTE.toJava(cfiAttribute).getValues())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_Value_getAttribute",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_Value_getAttribute(
            final IsolateThread ignoredThread,
            final DxfgCFIValueHandle cfiValue,
            @DxfgOut final DxfgCFIAttributeHandlePointer attribute
    ) {
        if (attribute.isNull()) {
            throw new IllegalArgumentException("The `attribute` pointer is null");
        }

        //noinspection DataFlowIssue
        attribute.write(NativeUtils.MAPPER_CFI_ATTRIBUTE.toNative(
                NativeUtils.MAPPER_CFI_VALUE.toJava(cfiValue).getAttribute()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_Value_getCode",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_Value_getCode(
            final IsolateThread ignoredThread,
            final DxfgCFIValueHandle cfiValue,
            @DxfgOut final CInt16Pointer code
    ) {
        if (code.isNull()) {
            throw new IllegalArgumentException("The `code` pointer is null");
        }

        //noinspection DataFlowIssue
        code.write(NativeUtils.MAPPER_CFI_VALUE.toJava(cfiValue).getCode());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_Value_getName",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_Value_getName(
            final IsolateThread ignoredThread,
            final DxfgCFIValueHandle cfiValue,
            @DxfgOut final CCharPointerPointer name
    ) {
        if (name.isNull()) {
            throw new IllegalArgumentException("The `name` pointer is null");
        }

        //noinspection DataFlowIssue
        name.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_CFI_VALUE.toJava(cfiValue).getName()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_CFI_Value_getDescription",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_CFI_Value_getDescription(
            final IsolateThread ignoredThread,
            final DxfgCFIValueHandle cfiValue,
            @DxfgOut final CCharPointerPointer description
    ) {
        if (description.isNull()) {
            throw new IllegalArgumentException("The `description` pointer is null");
        }

        //noinspection DataFlowIssue
        description.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_CFI_VALUE.toJava(cfiValue).getDescription()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_EMPTY",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_EMPTY(
            final IsolateThread ignoredThread,
            @DxfgOut final DxfgPriceIncrementsHandlePointer emptyPriceIncrements
    ) {
        if (emptyPriceIncrements.isNull()) {
            throw new IllegalArgumentException("The `emptyPriceIncrements` pointer is null");
        }

        emptyPriceIncrements.write(NativeUtils.MAPPER_PRICE_INCREMENTS.toNative(PriceIncrements.EMPTY));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_valueOf",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_valueOf(
            final IsolateThread ignoredThread,
            @CConst final CCharPointer text,
            @DxfgOut final DxfgPriceIncrementsHandlePointer priceIncrements
    ) {
        if (priceIncrements.isNull()) {
            throw new IllegalArgumentException("The `priceIncrements` pointer is null");
        }

        priceIncrements.write(NativeUtils.MAPPER_PRICE_INCREMENTS.toNative(
                PriceIncrements.valueOf(NativeUtils.MAPPER_STRING.toJava(text))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_valueOfIncrement",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_valueOfIncrement(
            final IsolateThread ignoredThread,
            final double increment,
            @DxfgOut final DxfgPriceIncrementsHandlePointer priceIncrements
    ) {
        if (priceIncrements.isNull()) {
            throw new IllegalArgumentException("The `priceIncrements` pointer is null");
        }

        priceIncrements.write(NativeUtils.MAPPER_PRICE_INCREMENTS.toNative(
                PriceIncrements.valueOf(increment)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_valueOfIncrements",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_valueOfIncrements(
            final IsolateThread ignoredThread,
            @CConst final DxfgDoubleList increments,
            @DxfgOut final DxfgPriceIncrementsHandlePointer priceIncrements
    ) {
        if (priceIncrements.isNull()) {
            throw new IllegalArgumentException("The `priceIncrements` pointer is null");
        }

        final int size = increments.isNull() ? 0 : Math.max(0, increments.getSize());

        if (size > 0 && increments.getElements().isNull()) {
            throw new IllegalArgumentException(
                    "The `increments` list of size " + size + " has a null elements pointer");
        }

        final double[] javaIncrements = new double[size];

        for (int i = 0; i < size; i++) {
            javaIncrements[i] = increments.getElements().addressOf(i).read();
        }

        priceIncrements.write(NativeUtils.MAPPER_PRICE_INCREMENTS.toNative(
                size == 0 ? PriceIncrements.valueOf("") : PriceIncrements.valueOf(javaIncrements)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_getText",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_getText(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            @DxfgOut final CCharPointerPointer text
    ) {
        if (text.isNull()) {
            throw new IllegalArgumentException("The `text` pointer is null");
        }

        //noinspection DataFlowIssue
        text.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements).getText()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_getPriceIncrements",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_getPriceIncrements(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            @DxfgOut final WordPointer increments
    ) {
        if (increments.isNull()) {
            throw new IllegalArgumentException("The `increments` pointer is null");
        }

        //noinspection DataFlowIssue
        final double[] javaIncrements = NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements).getPriceIncrements();
        final DxfgDoubleList list = UnmanagedMemory.calloc(SizeOf.get(DxfgDoubleList.class));

        if (javaIncrements.length > 0) {
            final CDoublePointer elements = UnmanagedMemory.calloc(
                    javaIncrements.length * SizeOf.get(CDoublePointer.class));

            for (int i = 0; i < javaIncrements.length; i++) {
                elements.addressOf(i).write(javaIncrements[i]);
            }

            list.setElements(elements);
        }

        list.setSize(javaIncrements.length);
        increments.write(list);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_getPriceIncrement",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_getPriceIncrement(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            @DxfgOut final CDoublePointer priceIncrement
    ) {
        if (priceIncrement.isNull()) {
            throw new IllegalArgumentException("The `priceIncrement` pointer is null");
        }

        //noinspection DataFlowIssue
        priceIncrement.write(
                NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements).getPriceIncrement());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_getPriceIncrementForPrice",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_getPriceIncrementForPrice(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            final double price,
            @DxfgOut final CDoublePointer priceIncrement
    ) {
        if (priceIncrement.isNull()) {
            throw new IllegalArgumentException("The `priceIncrement` pointer is null");
        }

        //noinspection DataFlowIssue
        priceIncrement.write(
                NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements).getPriceIncrement(price));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_getPriceIncrementForPriceAndDirection",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_getPriceIncrementForPriceAndDirection(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            final double price,
            final int direction,
            @DxfgOut final CDoublePointer priceIncrement
    ) {
        if (priceIncrement.isNull()) {
            throw new IllegalArgumentException("The `priceIncrement` pointer is null");
        }

        //noinspection DataFlowIssue
        priceIncrement.write(
                NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements)
                        .getPriceIncrement(price, direction));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_getPricePrecision",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_getPricePrecision(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            @DxfgOut final CInt32Pointer pricePrecision
    ) {
        if (pricePrecision.isNull()) {
            throw new IllegalArgumentException("The `pricePrecision` pointer is null");
        }

        //noinspection DataFlowIssue
        pricePrecision.write(
                NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements)
                        .getPricePrecision());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_getPricePrecisionForPrice",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_getPricePrecisionForPrice(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            final double price,
            @DxfgOut final CInt32Pointer pricePrecision
    ) {
        if (pricePrecision.isNull()) {
            throw new IllegalArgumentException("The `pricePrecision` pointer is null");
        }

        //noinspection DataFlowIssue
        pricePrecision.write(
                NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements)
                        .getPricePrecision(price));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_roundPrice",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_roundPrice(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            final double price,
            @DxfgOut final CDoublePointer roundedPrice
    ) {
        if (roundedPrice.isNull()) {
            throw new IllegalArgumentException("The `roundedPrice` pointer is null");
        }

        //noinspection DataFlowIssue
        roundedPrice.write(
                NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements).roundPrice(price));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_roundPriceWithDirection",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_roundPriceWithDirection(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            final double price,
            final int direction,
            @DxfgOut final CDoublePointer roundedPrice
    ) {
        if (roundedPrice.isNull()) {
            throw new IllegalArgumentException("The `roundedPrice` pointer is null");
        }

        //noinspection DataFlowIssue
        roundedPrice.write(
                NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements).roundPrice(price, direction));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_roundPriceWithRoundingMode",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_roundPriceWithRoundingMode(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            final double price,
            final DxfgRoundingMode roundingMode,
            @DxfgOut final CDoublePointer roundedPrice
    ) {
        if (roundedPrice.isNull()) {
            throw new IllegalArgumentException("The `roundedPrice` pointer is null");
        }

        //noinspection DataFlowIssue
        roundedPrice.write(
                NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements)
                        .roundPrice(price, roundingMode.getRoundingMode()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_incrementPrice",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_incrementPrice(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            final double price,
            final int direction,
            @DxfgOut final CDoublePointer incrementedPrice
    ) {
        if (incrementedPrice.isNull()) {
            throw new IllegalArgumentException("The `incrementedPrice` pointer is null");
        }

        //noinspection DataFlowIssue
        incrementedPrice.write(
                NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements)
                        .incrementPrice(price, direction));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceIncrements_incrementPriceWithStep",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceIncrements_incrementPriceWithStep(
            final IsolateThread ignoredThread,
            final DxfgPriceIncrementsHandle priceIncrements,
            final double price,
            final int direction,
            final double step,
            @DxfgOut final CDoublePointer incrementedPrice
    ) {
        if (incrementedPrice.isNull()) {
            throw new IllegalArgumentException("The `incrementedPrice` pointer is null");
        }

        //noinspection DataFlowIssue
        incrementedPrice.write(
                NativeUtils.MAPPER_PRICE_INCREMENTS.toJava(priceIncrements)
                        .incrementPrice(price, direction, step));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_double_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_double_list_release(
            final IsolateThread thread,
            final DxfgDoubleList list
    ) {
        if (list.isNull()) {
            return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
        }

        if (list.getElements().isNonNull()) {
            UnmanagedMemory.free(list.getElements());
        }

        UnmanagedMemory.free(list);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_string_to_double_map_entry_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_string_to_double_map_entry_list_release(
            final IsolateThread thread,
            final DxfgStringToDoubleMapEntryList list
    ) {
        if (list.isNull()) {
            return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
        }

        final DxfgStringToDoubleMapEntryPointer elements = list.getElements();

        // An empty map may come with a non-NULL array of size 0: it is freed too.
        if (elements.isNonNull()) {
            for (int i = 0; i < list.getSize(); i++) {
                NativeUtils.MAPPER_STRING.release(elements.addressOf(i).getKey());
            }

            UnmanagedMemory.free(elements);
        }

        UnmanagedMemory.free(list);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_cfi_value_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_cfi_value_list_release(
            final IsolateThread thread,
            final DxfgCFIValueList values
    ) {
        NativeUtils.MAPPER_CFI_VALUES.release(values);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
