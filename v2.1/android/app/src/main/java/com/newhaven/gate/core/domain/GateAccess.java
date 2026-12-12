package com.newhaven.gate.core.domain;

import com.newhaven.gate.core.domain.Access.Reply;
import com.newhaven.gate.core.domain.Access.Request;
import java.util.function.Consumer;

public interface GateAccess {
    Phone load(boolean replace) throws Exception;
    boolean hasPermissions();
    void stop();

    record Phone(byte[] gateId, byte[] phoneId, String request, String scope, Connection connection) {}

    interface Connection {
        Exchange prepare(Request request, Consumer<Outcome> finished);
    }

    interface Exchange {
        int operation();
        void start();
        void cancel();
    }

    record Outcome(Reply receipt, String error, boolean uncertain) {
        public static Outcome finish(Request request, Reply receipt, String message, boolean consumedByTls) {
            return new Outcome(receipt, message, receipt == null && request.needsReceipt() && consumedByTls);
        }
    }
}
