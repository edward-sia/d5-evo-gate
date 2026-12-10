plugins {
    id("com.android.application") version "9.1.1"
}

android {
    namespace = "com.newhaven.bench"
    compileSdk = 34
    defaultConfig {
        applicationId = "com.newhaven.gate.bench"
        minSdk = 26
        targetSdk = 34
        versionCode = 1
        versionName = "0.1"
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

abstract class BenchTrust : DefaultTask() {
    @get:InputFile abstract val root: RegularFileProperty
    @get:InputFile abstract val gate: RegularFileProperty
    @get:OutputDirectory abstract val output: DirectoryProperty

    @TaskAction fun copyCertificates() {
        val directory = output.get().asFile
        directory.mkdirs()
        for (source in listOf(root, gate)) {
            val file = source.get().asFile
            file.copyTo(directory.resolve(file.name), overwrite = true)
        }
    }
}

androidComponents {
    beforeVariants(selector().withBuildType("release")) { it.enable = false }
    onVariants { variant ->
        val trust = tasks.register<BenchTrust>("copyBenchTrust") {
            root.set(layout.projectDirectory.file("../.local/public/root.der"))
            gate.set(layout.projectDirectory.file("../.local/public/gate.der"))
            output.set(layout.buildDirectory.dir("benchTrust"))
        }
        variant.sources.assets?.addGeneratedSourceDirectory(trust, BenchTrust::output)
    }
}
