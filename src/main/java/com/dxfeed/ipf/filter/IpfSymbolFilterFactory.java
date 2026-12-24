// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.ipf.filter;

import com.devexperts.qd.DataScheme;
import com.devexperts.qd.util.QDConfig;
import com.dxfeed.sdk.ipf.KeyedLock;
import java.util.ArrayList;
import java.util.List;

/**
 * Creates the filters as {@link IPFSymbolFilter#create} does, but a creation that failed leaves nothing behind. QD
 * puts a dynamic filter into the {@link IPFRegistry} before it reads the source. After an {@link java.io.IOException}
 * the next creation with the same specification gets the old error; after any other exception (trading hours that
 * cannot be parsed, a port out of range) the filter stays in the state of reading, and the next creation waits for it
 * forever.
 * The class is in the package of QD for the access to the registry.
 */
public final class IpfSymbolFilterFactory {

    // One creation of a specification at a time: another one must not start to wait for a filter that fails.
    private static final KeyedLock CREATIONS = new KeyedLock();

    private IpfSymbolFilterFactory() {
    }

    /**
     * Creates the filter of a specification {@code ipf[...]} or returns the shared one if it is dynamic.
     */
    public static IPFSymbolFilter create(final DataScheme scheme, final String spec) {
        final IPFSymbolFilter candidate = newFilter(scheme, spec);

        if (!candidate.isDynamic()) {
            return IPFSymbolFilter.create(scheme, spec);
        }

        // The name is the specification without the user and the password, as in the registry.
        return CREATIONS.call(candidate.toString(), () -> createShared(scheme, spec, candidate));
    }

    private static IPFSymbolFilter createShared(final DataScheme scheme, final String spec,
            final IPFSymbolFilter candidate) {
        // The registry holds weak references: this one keeps the filter that QD uses below.
        final IPFSymbolFilter shared = IPFRegistry.registerShared(candidate);
        boolean created = false;

        try {
            final IPFSymbolFilter filter = IPFSymbolFilter.create(scheme, spec);
            created = true;

            return filter;
        } finally {
            if (!created) {
                replace(shared, newFilter(scheme, spec));
            }
        }
    }

    // A new filter in the place of the failed one: it is not read yet, the next creation reads it.
    private static void replace(final IPFSymbolFilter failed, final IPFSymbolFilter fresh) {
        if (IPFRegistry.registerShared(fresh) == failed) {
            IPFRegistry.registerUpdate(fresh);
        }
    }

    private static IPFSymbolFilter newFilter(final DataScheme scheme, final String spec) {
        final List<String> properties = new ArrayList<>();
        final IPFSymbolFilter.Config config = new IPFSymbolFilter.Config();

        QDConfig.parseProperties(spec, properties);
        QDConfig.setProperties(config, properties.subList(1, properties.size()));
        config.validate();

        return new IPFSymbolFilter(scheme, QDConfig.unescape(properties.get(0)), config, null);
    }
}