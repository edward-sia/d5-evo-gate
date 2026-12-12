package com.newhaven.gate.core.domain;

import com.newhaven.gate.core.domain.Access.Request;

public interface Journal {
    boolean record(Request request);
    void clearPending();
    int pending();
    String target();
    long baseRevision();
    boolean desiredEnabled();
    void confirm(int role, String label, boolean legacy);
    void rememberLegacy();
    void forgetConfirmation(int role);
    String confirmation();
    int role(int fallback);
    boolean legacy();
}
