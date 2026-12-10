import java.security.MessageDigest
import java.security.cert.CertificateFactory
import java.security.cert.X509Certificate

plugins {
    id("com.android.application")
}

android {
    namespace = "com.newhaven.gate"
    compileSdk = 34
    defaultConfig {
        applicationId = "com.newhaven.gate"
        minSdk = 26
        targetSdk = 34
        versionCode = 3
        versionName = "2.1"
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
    }
    sourceSets["main"].apply {
        java.srcDir("../shared")
        res.srcDir("../app/src/main/res")
    }
    sourceSets["test"].resources.srcDir("../../test/fixtures/access-v2")
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

abstract class PublicTrust : DefaultTask() {
    @get:InputFile abstract val root: RegularFileProperty
    @get:InputFile abstract val gate: RegularFileProperty
    @get:InputFile abstract val serverName: RegularFileProperty
    @get:InputFile abstract val pin: RegularFileProperty
    @get:Input abstract val release: Property<Boolean>
    @get:Input abstract val releasePin: Property<String>
    @get:OutputDirectory abstract val output: DirectoryProperty

    @TaskAction fun prepare() {
        fun certificate(file: File): X509Certificate {
            val certificate = file.inputStream().use {
                CertificateFactory.getInstance("X.509").generateCertificate(it) as X509Certificate
            }
            check(certificate.encoded.contentEquals(file.readBytes())) { "Expected exactly one DER certificate" }
            certificate.checkValidity()
            return certificate
        }
        val ca = certificate(root.get().asFile)
        val leaf = certificate(gate.get().asFile)
        check(ca.basicConstraints >= 0 && leaf.basicConstraints < 0) { "Invalid gate certificate chain" }
        leaf.verify(ca.publicKey)
        val name = serverName.get().asFile.readText().trim()
        check(name.matches(Regex("[a-zA-Z0-9.-]{1,253}")) &&
            leaf.subjectAlternativeNames.orEmpty().any { it[0] == 2 && name.equals(it[1] as? String, true) }) {
            "Gate certificate must cover the configured server name"
        }
        val fingerprint = MessageDigest.getInstance("SHA-256").digest(leaf.publicKey.encoded)
            .joinToString("") { "%02x".format(it) }
        check(pin.get().asFile.readText().trim().equals(fingerprint, true)) { "Gate public pin mismatch" }
        if (release.get()) {
            check(name == "gate.local" && releasePin.get().equals(fingerprint, true)) {
                "Release requires gate.local and an independently checked -PgatePinHex"
            }
        }
        val dir = output.get().asFile
        dir.mkdirs()
        for (file in listOf(root, gate, serverName)) {
            file.get().asFile.copyTo(dir.resolve(file.get().asFile.name), overwrite = true)
        }
    }
}

val trustDir = rootProject.file(providers.gradleProperty("gateTrustDir").orNull ?: "../.gate-local/v2/public")
val approvedPin = providers.gradleProperty("gatePinHex").orElse("")
androidComponents {
    onVariants { variant ->
        val trust = tasks.register<PublicTrust>("prepare" + variant.name.replaceFirstChar { it.uppercase() } + "Trust") {
            // Certificate validity changes with time even when every input file is unchanged.
            outputs.upToDateWhen { false }
            root.fileValue(trustDir.resolve("root.der"))
            gate.fileValue(trustDir.resolve("gate.der"))
            serverName.fileValue(trustDir.resolve("server-name.txt"))
            pin.fileValue(trustDir.resolve("pin.hex"))
            release.set(variant.buildType == "release")
            releasePin.set(approvedPin)
            output.set(layout.buildDirectory.dir("gateTrust/" + variant.name))
        }
        variant.sources.assets?.addGeneratedSourceDirectory(trust, PublicTrust::output)
    }
}

dependencies {
    implementation("androidx.appcompat:appcompat:1.7.0")
    implementation("com.google.android.material:material:1.12.0")
    implementation("com.google.zxing:core:3.5.3")
    implementation("com.journeyapps:zxing-android-embedded:4.3.0")
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.json:json:20240303")
    androidTestImplementation("androidx.test:runner:1.6.2")
    androidTestImplementation("androidx.test.ext:junit:1.2.1")
}
