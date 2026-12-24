// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import com.dxfeed.sdk.javac.JavaObjectHandler;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.struct.CStruct;

/**
 * {@code dxfg_v4_ipf_symbol_filter_t}: the handle of an {@link IpfSymbolFilter}.
 */
@CContext(IpfV4Directives.class)
@CStruct("dxfg_v4_ipf_symbol_filter_t")
public interface DxfgIpfSymbolFilterHandle extends JavaObjectHandler<IpfSymbolFilter> {
}