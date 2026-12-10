import Darwin
import Foundation
import Network
import Security

struct BenchError: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
}

func check(_ status: OSStatus, _ operation: String) throws {
    guard status == errSecSuccess else { throw BenchError("\(operation) failed (\(status))") }
}

// One connection on the main queue. Network.framework owns TLS and the
// Keychain signing handle. The other end of a private Unix socket carries
// encrypted records to and from the ordered Bluetooth byte stream.
final class GateTLS {
    var onCiphertext: (Data) -> Void = { _ in }
    var onAuthenticated: () -> Void = {}
    var onPlaintext: (Data) -> Void = { _ in }
    var onError: (String) -> Void = { _ in }

    private let identity: sec_identity_t
    private let serverName: String
    private let root: SecCertificate
    private let expectedKey: Data
    private var directory: URL?
    private var listener: NWListener?
    private var client: NWConnection?
    private var carrier: NWConnection?
    private var verified = false
    private var requestedIdentity = false
    private var authenticated = false
    private var closed = false
    private var pendingBytes = 0
    private static let suite = tls_ciphersuite_t.ECDHE_ECDSA_WITH_AES_128_GCM_SHA256

    init(identity: SecIdentity, serverName: String, root: Data, pinnedLeaf: Data) throws {
        guard let local = sec_identity_create(identity),
              let anchor = SecCertificateCreateWithData(nil, root as CFData),
              let leaf = SecCertificateCreateWithData(nil, pinnedLeaf as CFData)
        else { throw BenchError("Missing or invalid TLS identity") }
        self.serverName = serverName
        self.identity = local
        self.root = anchor
        expectedKey = try Self.keyBytes(leaf)
    }

    static func keyBytes(_ cert: SecCertificate) throws -> Data {
        guard let key = SecCertificateCopyKey(cert),
              let bytes = SecKeyCopyExternalRepresentation(key, nil) as Data?,
              bytes.count == 65, bytes.first == 4 else { throw BenchError("Expected a P-256 public key") }
        return bytes
    }

    static func verifyGate(_ trust: SecTrust, root: SecCertificate, serverName: String, expectedKey: Data) throws {
        try check(SecTrustSetPolicies(trust, SecPolicyCreateSSL(true, serverName as CFString)), "Host policy")
        try check(SecTrustSetAnchorCertificates(trust, [root] as CFArray), "Gate CA")
        try check(SecTrustSetAnchorCertificatesOnly(trust, true), "Local trust")
        try check(SecTrustSetNetworkFetchAllowed(trust, false), "Offline trust")
        guard SecTrustEvaluateWithError(trust, nil),
              let chain = SecTrustCopyCertificateChain(trust) as? [SecCertificate],
              let leaf = chain.first else { throw BenchError("Gate certificate validation failed") }
        guard try Self.keyBytes(leaf) == expectedKey else { throw BenchError("Wrong gate pin") }
    }

    private func tlsOptions() -> NWProtocolTLS.Options {
        let tls = NWProtocolTLS.Options()
        let options = tls.securityProtocolOptions
        sec_protocol_options_set_min_tls_protocol_version(options, .TLSv12)
        sec_protocol_options_set_max_tls_protocol_version(options, .TLSv12)
        sec_protocol_options_append_tls_ciphersuite(options, Self.suite)
        sec_protocol_options_set_tls_server_name(options, serverName)
        sec_protocol_options_set_peer_authentication_required(options, true)
        sec_protocol_options_set_tls_tickets_enabled(options, false)
        sec_protocol_options_set_tls_resumption_enabled(options, false)
        sec_protocol_options_set_tls_false_start_enabled(options, false)
        sec_protocol_options_set_tls_renegotiation_enabled(options, false)
        let trustQueue = DispatchQueue(label: "GateTLS.trust")
        sec_protocol_options_set_verify_block(options, { [weak self, root, serverName, expectedKey] _, trust, complete in
            let result = Result {
                try Self.verifyGate(sec_trust_copy_ref(trust).takeRetainedValue(), root: root,
                                    serverName: serverName, expectedKey: expectedKey)
            }
            DispatchQueue.main.async { [weak self] in
                guard let self, !self.closed else { return complete(false) }
                switch result {
                case .success:
                    self.verified = true
                    complete(true)
                case .failure(let error):
                    complete(false)
                    self.fail(error.localizedDescription)
                }
            }
        }, trustQueue)
        sec_protocol_options_set_challenge_block(options, { [weak self] _, complete in
            guard let self, !self.closed, self.verified else { return complete(nil) }
            self.requestedIdentity = true
            complete(self.identity)
        }, .main)
        return tls
    }

    func start() throws {
        guard !closed, client == nil else { throw BenchError("TLS session already used") }
        // mkdtemp atomically creates a 0700 directory. Keep the entire socket
        // path within Darwin's sockaddr_un limit, including its trailing NUL.
        #if targetEnvironment(simulator)
        let base = "/tmp"
        #else
        let base = FileManager.default.temporaryDirectory.path
        #endif
        var template = Array((base + "/gXXXXXX").utf8CString)
        guard template.count + 2 <= MemoryLayout.size(ofValue: sockaddr_un().sun_path),
              mkdtemp(&template) != nil else { throw BenchError("Cannot create private TLS endpoint") }
        let folder = URL(fileURLWithPath: String(cString: template), isDirectory: true)
        directory = folder
        let endpoint = NWEndpoint.unix(path: folder.appendingPathComponent("s").path)
        let parameters = NWParameters.tcp
        parameters.requiredLocalEndpoint = endpoint
        let listener = try NWListener(using: parameters)
        self.listener = listener
        let client = NWConnection(to: endpoint, using: NWParameters(tls: tlsOptions()))
        self.client = client
        listener.newConnectionHandler = { [weak self] connection in
            guard let self, !self.closed, self.carrier == nil else { return connection.cancel() }
            self.carrier = connection
            connection.stateUpdateHandler = { [weak self] state in
                guard let self, !self.closed else { return }
                switch state {
                case .ready:
                    self.closeListener()
                    self.read(connection, encrypted: true)
                case .failed(let error), .waiting(let error): self.fail(error.localizedDescription)
                default: break
                }
            }
            connection.start(queue: .main)
        }
        listener.stateUpdateHandler = { [weak self] state in
            guard let self, !self.closed else { return }
            switch state {
            case .ready: self.client?.start(queue: .main)
            case .failed(let error), .waiting(let error): self.fail(error.localizedDescription)
            default: break
            }
        }
        client.stateUpdateHandler = { [weak self] state in
            guard let self, !self.closed else { return }
            switch state {
            case .ready: self.didAuthenticate()
            case .failed(let error), .waiting(let error): self.fail("TLS failed (\(error))")
            default: break
            }
        }
        listener.start(queue: .main)
    }

    private func didAuthenticate() {
        guard verified, requestedIdentity, !authenticated, let client,
              let tls = client.metadata(definition: NWProtocolTLS.definition) as? NWProtocolTLS.Metadata,
              sec_protocol_metadata_get_negotiated_tls_protocol_version(tls.securityProtocolMetadata) == .TLSv12,
              sec_protocol_metadata_get_negotiated_tls_ciphersuite(tls.securityProtocolMetadata) == Self.suite
        else { return fail("Incomplete mutual TLS authentication") }
        authenticated = true
        read(client, encrypted: false)
        onAuthenticated()
    }

    private func read(_ connection: NWConnection, encrypted: Bool) {
        connection.receive(minimumIncompleteLength: 1, maximumLength: 4096) { [weak self, weak connection] data, _, done, error in
            guard let self, let connection, !self.closed else { return }
            if let error { return self.fail(error.localizedDescription) }
            if let data, !data.isEmpty {
                if encrypted { self.onCiphertext(data) } else { self.onPlaintext(data) }
            }
            guard !self.closed else { return }
            if done { return self.disconnected() }
            self.read(connection, encrypted: encrypted)
        }
    }

    func receive(_ ciphertext: Data) { write(ciphertext, to: carrier) }

    func send(_ plaintext: Data) {
        guard authenticated else { return fail("TLS authentication pending") }
        write(plaintext, to: client)
    }

    private func write(_ bytes: Data, to connection: NWConnection?) {
        guard !closed else { return }
        guard let connection, !bytes.isEmpty, bytes.count <= 32768 - pendingBytes
        else { return fail("Invalid or excessive TLS input") }
        let count = bytes.count
        pendingBytes += count
        connection.send(content: bytes, completion: .contentProcessed { [weak self] error in
            guard let self, !self.closed else { return }
            self.pendingBytes -= count
            if let error { self.fail(error.localizedDescription) }
        })
    }

    func disconnected() { fail("Connection ended before acknowledgement") }

    private func fail(_ message: String) {
        guard !closed else { return }
        let report = onError
        stop()
        report(message)
    }

    private func closeListener() {
        listener?.cancel()
        listener = nil
        if let directory { try? FileManager.default.removeItem(at: directory) }
        directory = nil
    }

    func stop() {
        closed = true
        closeListener()
        client?.cancel()
        carrier?.cancel()
        client = nil
        carrier = nil
        onCiphertext = { _ in }
        onAuthenticated = {}
        onPlaintext = { _ in }
        onError = { _ in }
    }

    deinit { stop() }
}
