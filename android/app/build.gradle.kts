plugins {
    id("com.android.application")
}

android {
    namespace = "com.leaguesoccer.game"
    compileSdk = 35
    ndkVersion = "27.2.12479018"

    defaultConfig {
        applicationId = "com.leaguesoccer.game"
        minSdk = 21
        targetSdk = 35
        versionCode = 43
        versionName = "0.8.42"
        manifestPlaceholders["appName"] = "League Soccer"

        externalNativeBuild {
            cmake {
                cppFlags("-std=c++20")
                arguments(
                    "-DGAMEPLAYFOOTBALL_BUILD_GAME=ON",
                    "-DBUILD_TESTING=OFF",
                    "-DGAMEPLAYFOOTBALL_USE_SOKOL_GFX=ON",
                    "-DGAMEPLAYFOOTBALL_USE_RMLUI=ON",
                    "-DGAMEPLAYFOOTBALL_USE_WEBRTC=ON",
                    "-DGAMEPLAYFOOTBALL_USE_MBEDTLS=ON",
                    "-DGAMEPLAYFOOTBALL_USE_CURL=OFF",
                    "-DANDROID_PLATFORM=android-21",
                    "-DANDROID_STL=c++_shared"
                )
            }
        }
    }

    buildFeatures {
        buildConfig = true
    }

    signingConfigs {
        getByName("debug") {
            storeFile = file("universal-debug.keystore")
            storePassword = "android"
            keyAlias = "androiddebugkey"
            keyPassword = "android"
        }
    }

    val targetAbiProp = (project.findProperty("targetAbi") as String?)?.trim().orEmpty()
    val resolvedPhoneAbis = if (targetAbiProp.isNotEmpty()) {
        targetAbiProp.split(",").map { it.trim() }.filter { it.isNotEmpty() }
    } else {
        listOf("arm64-v8a", "armeabi-v7a")
    }

    flavorDimensions += "device"
    productFlavors {
        create("phone") {
            dimension = "device"
            ndk {
                abiFilters += resolvedPhoneAbis
            }
        }
        create("tv") {
            dimension = "device"
            ndk {
                abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64")
            }
        }
        create("lite") {
            dimension = "device"
            applicationIdSuffix = ".lite"
            versionNameSuffix = "-lite"
            manifestPlaceholders["appName"] = "League Soccer Lite"
            ndk {
                abiFilters += if (targetAbiProp.isNotEmpty()) resolvedPhoneAbis else listOf("armeabi-v7a")
            }
            externalNativeBuild {
                cmake {
                    arguments("-DGAMEPLAYFOOTBALL_ANDROID_LITE=ON")
                }
            }
        }
    }

    packaging {
        jniLibs {
            useLegacyPackaging = true
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    externalNativeBuild {
        cmake {
            path = file("../../CMakeLists.txt")
            version = "3.22.1"
        }
    }

    sourceSets {
        getByName("main") {
            java.srcDirs("src/main/java")
        }
        getByName("phone") {
            assets.srcDirs("build/generated/game_assets")
        }
        getByName("tv") {
            assets.srcDirs("build/generated/game_assets")
        }
        getByName("lite") {
            assets.srcDirs("build/generated/lite_game_assets")
        }
    }

    androidResources {
        noCompress += listOf("ktx2", "sqlite", "mp3", "wav", "ogg", "ttf", "pem", "rml", "rcss")
    }
}

val syncGameAssets = tasks.register<Sync>("syncGameAssets") {
    val dataRoot = file("../../data")
    into(layout.buildDirectory.dir("generated/game_assets"))
    from(dataRoot) {
        include("football.config", "online_config.json", "gamecontrollerdb.txt")
        include("certs/**", "databases/**", "locale/**", "media/**", "ui/**")
    }
}

val syncLiteGameAssets = tasks.register<Sync>("syncLiteGameAssets") {
    val dataRoot = file("../../data")
    into(layout.buildDirectory.dir("generated/lite_game_assets"))
    from(dataRoot) {
        include("football.config", "online_config.json", "gamecontrollerdb.txt")
        include("certs/**", "databases/**", "locale/**", "media/**", "ui/**")
        exclude("media/menu/pes13_video/**")
        exclude("media/menu/credits/**")
        exclude("media/menu/controller/controller_left_*.ktx2")
        exclude("media/menu/controller/controller_right_*.ktx2")
        exclude("media/objects/stadiums/kadikoy/**")
        exclude("media/objects/stadiums/champions/**")
        exclude("media/objects/stadiums/aslantepe/**")
        exclude("media/objects/stadiums/ataturk/**")
        exclude("media/objects/stadiums/themes/**")
        exclude("media/sounds/commentary/**")
        exclude("media/sounds/chants/**")
        exclude("media/sounds/goal_music/**")
        exclude("media/sounds/menu/**")
        exclude("media/sounds/menu_track_*")
        exclude("media/sounds/menu_bgm.*")
    }
}

tasks.named("preBuild") {
    dependsOn(syncGameAssets, syncLiteGameAssets)
}
