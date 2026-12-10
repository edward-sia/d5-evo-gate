pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}

dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
    }
}

rootProject.name = "Newhaven"
include(":app")

// Keep the legacy build independent of local v2 trust material.
if (providers.gradleProperty("gateV2").orNull == "true") include(":access")
