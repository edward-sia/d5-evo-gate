package com.newhaven.gate.core.data.identity;

import static org.junit.Assert.*;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import org.junit.Test;

public class KeySelectionTest {
    private final List<String> effects = new ArrayList<>();
    private boolean commit = true, failExport, failLoad;
    private String previous = "device-A0-selected";
    private String generated;

    private final KeySelection.Store<String> keys = new KeySelection.Store<>() {
        public String selected(String scope) { assertEquals("device-A0", scope); return previous; }
        public boolean contains(String alias) { return alias.equals("device-A0-selected"); }
        public void generate(String alias) { generated = alias; effects.add("generate"); }
        public String load(String alias) throws Exception {
            effects.add("load");
            if (failLoad) throw new IOException();
            return alias;
        }
        public boolean select(String scope, String alias) {
            effects.add("select");
            if (commit) previous = alias;
            return commit;
        }
        public void delete(String alias) { effects.add(alias.equals(generated) ? "delete-new" : "delete-old"); }
        public void exportCertificate(String alias) throws Exception {
            assertEquals(previous, alias);
            effects.add("export");
            if (failExport) throw new IOException();
        }
    };

    private String open(boolean replace) throws Exception {
        return KeySelection.open(keys, KeySelection.scope(new byte[]{(byte) 0xa0}), replace);
    }

    @Test public void reopensSelectedAliasAndRebuildsExport() throws Exception {
        assertEquals("A0-02", KeySelection.preferences(new byte[]{(byte) 0xa0}, new byte[]{2}));
        assertEquals(previous, open(false));
        assertEquals(List.of("load", "export"), effects);
    }

    @Test public void missingAliasRegeneratesUnderSameName() throws Exception {
        previous = "device-A0-missing";
        assertEquals(previous, open(false));
        assertEquals(previous, generated);
        assertEquals(List.of("generate", "load", "export"), effects);
    }

    @Test public void unsupportedKeyStopsBeforeSavingOrExport() {
        failLoad = true;
        assertThrows(IOException.class, () -> open(true));
        assertEquals(List.of("generate", "load"), effects);
    }

    @Test public void failedSelectionDropsOnlyNewKey() {
        commit = false;
        assertThrows(IOException.class, () -> open(true));
        assertEquals(List.of("generate", "load", "select", "delete-new"), effects);
    }

    @Test public void failedExportLeavesReplacementSelectedAndOldKeyDeleted() {
        failExport = true;
        assertThrows(IOException.class, () -> open(true));
        assertEquals(generated, previous);
        assertTrue(generated.startsWith("device-A0-"));
        assertEquals(List.of("generate", "load", "select", "delete-old", "export"), effects);
    }
}
