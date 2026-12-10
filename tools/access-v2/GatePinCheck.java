// Desktop JCA interoperability check for the public, synthetic Phase 1 fixtures.
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.KeyFactory;
import java.security.MessageDigest;
import java.security.spec.X509EncodedKeySpec;
import java.util.Base64;
import java.util.HexFormat;

class GatePinCheck {
    static byte[] fingerprint(Path file) throws Exception {
        byte[] der = Base64.getDecoder().decode(Files.readString(file).trim());
        var publicKey = KeyFactory.getInstance("EC").generatePublic(new X509EncodedKeySpec(der));
        return MessageDigest.getInstance("SHA-256").digest(publicKey.getEncoded());
    }

    public static void main(String[] args) throws Exception {
        Path directory = Path.of(args[0]);
        byte[] pin = HexFormat.of().parseHex(Files.readString(directory.resolve("gate-pin.hex")).trim());
        if (!MessageDigest.isEqual(pin, fingerprint(directory.resolve("gate-public.spki.b64")))) {
            throw new AssertionError("Expected gate key did not match");
        }
        if (MessageDigest.isEqual(pin, fingerprint(directory.resolve("other-public.spki.b64")))) {
            throw new AssertionError("Unexpected gate key matched");
        }
        System.out.println("Java: expected gate key matched and other key rejected");
    }
}
