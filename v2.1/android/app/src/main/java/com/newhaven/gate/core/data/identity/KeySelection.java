package com.newhaven.gate.core.data.identity;

import com.newhaven.gate.core.domain.Access;
import java.io.IOException;
import java.util.UUID;

final class KeySelection {
    interface Store<T> {
        String selected(String scope);
        boolean contains(String alias) throws Exception;
        void generate(String alias) throws Exception;
        T load(String alias) throws Exception;
        boolean select(String scope, String alias);
        void delete(String alias) throws Exception;
        void exportCertificate(T identity) throws Exception;
    }

    static String scope(byte[] gateId) { return "device-" + Access.hex(gateId); }

    static String preferences(byte[] gateId, byte[] phoneId) {
        return Access.hex(gateId) + "-" + Access.hex(phoneId);
    }

    static <T> T open(Store<T> store, String scope, boolean replace) throws Exception {
        String previous = store.selected(scope);
        String alias = replace ? scope + "-" + UUID.randomUUID() : previous;
        if (!store.contains(alias)) store.generate(alias);
        T identity = store.load(alias);
        if (replace && !store.select(scope, alias)) {
            store.delete(alias);
            throw new IOException("Could not save this phone's key selection.");
        }
        if (replace && store.contains(previous)) store.delete(previous);
        store.exportCertificate(identity);
        return identity;
    }

    private KeySelection() {}
}
