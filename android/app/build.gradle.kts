import java.util.Properties

// Clé de publication : hors du dépôt, dans ~/.config/silkyos/signing.properties (à sauvegarder !).
// Absente : la version release est signée avec la clé de debug.
val signature = Properties().apply {
    val f = file("${System.getProperty("user.home")}/.config/silkyos/signing.properties")
    if (f.exists()) f.inputStream().use { load(it) }
}

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "com.silkyos.compagnon"
    compileSdk {
        version = release(37) { minorApiLevel = 2 }
    }

    defaultConfig {
        applicationId = "com.silkyos.compagnon"
        minSdk = 33          // Android 13 : API Bluetooth modernes (écritures GATT sans état partagé)
        targetSdk = 36
        versionCode = 20     // Suit le build de SilkyOS
        versionName = "0.20"
    }

    signingConfigs {
        if (signature.containsKey("storeFile")) create("publication") {
            storeFile = file(signature.getProperty("storeFile"))
            storePassword = signature.getProperty("storePassword")
            keyAlias = signature.getProperty("keyAlias")
            keyPassword = signature.getProperty("keyPassword")
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"))
            signingConfig = signingConfigs.findByName("publication") ?: signingConfigs.getByName("debug")
        }
    }

    buildFeatures { compose = true }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2026.12.00")
    implementation(composeBom)
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.activity:activity-compose:1.13.0")
    implementation("androidx.core:core-ktx:1.19.1")
    implementation("androidx.work:work-runtime-ktx:2.12.0")
    implementation("com.materialkolor:material-kolor:5.0.1")   // Palette Material You calculée ici
}
