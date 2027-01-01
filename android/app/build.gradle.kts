plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.serviciosderadio.talk"
    compileSdk = 34

    defaultConfig {
        applicationId = "com.serviciosderadio.talk"
        minSdk = 26
        targetSdk = 34
        versionCode = 3
        versionName = "0.1.2"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") }
        externalNativeBuild { cmake { arguments += "-DANDROID_STL=c++_shared" } }
    }

    externalNativeBuild { cmake { path = file("src/main/cpp/CMakeLists.txt") } }

    // Firma de verdad: la clave esta en los secretos del repositorio y en la
    // boveda. Sin ella (una compilacion suelta) se firma como debug, pero esa
    // firma no vale para publicar: cada maquina tiene la suya y Android no
    // deja instalar una version encima de otra con firma distinta.
    val almacen = System.getenv("ANDROID_KEYSTORE_PATH")
    val claveAlmacen = System.getenv("ANDROID_KEYSTORE_PASSWORD")
    val aliasClave = System.getenv("ANDROID_KEY_ALIAS")
    val claveClave = System.getenv("ANDROID_KEY_PASSWORD")

    signingConfigs {
        if (almacen != null && claveAlmacen != null && aliasClave != null && claveClave != null) {
            create("publicacion") {
                storeFile = file(almacen)
                storePassword = claveAlmacen
                keyAlias = aliasClave
                keyPassword = claveClave
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            if (signingConfigs.findByName("publicacion") != null) {
                signingConfig = signingConfigs.getByName("publicacion")
            }
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
}

dependencies {
    implementation("androidx.appcompat:appcompat:1.7.0")
}
