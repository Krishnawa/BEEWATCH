plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "com.beewatch.app"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.beewatch.app"
        minSdk = 26          // Android 8.0
        targetSdk = 35
        versionCode = 6
        versionName = "1.4.0"
    }

    // One fixed key for every build (CI and Android Studio), so a new APK
    // installs OVER the old one and your saved journeys stay. This key is
    // public (it is in the repo): fine for installing on your own phone,
    // but make a private one before publishing on Google Play.
    signingConfigs {
        create("sideload") {
            storeFile = file("beewatch-sideload.keystore")
            storePassword = "beewatch"
            keyAlias = "beewatch"
            keyPassword = "beewatch"
        }
    }

    buildTypes {
        debug {
            signingConfig = signingConfigs.getByName("sideload")
        }
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.getByName("sideload")
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    testOptions {
        unitTests.isIncludeAndroidResources = true
    }
    kotlinOptions {
        jvmTarget = "17"
    }
    buildFeatures {
        compose = true
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2024.12.01")
    implementation(composeBom)
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.ui:ui-tooling-preview")
    debugImplementation("androidx.compose.ui:ui-tooling")

    implementation("androidx.core:core-ktx:1.15.0")
    implementation("androidx.activity:activity-compose:1.9.3")
    implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.8.7")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.8.7")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.9.0")

    // OpenStreetMap map view (no API key needed)
    implementation("org.osmdroid:osmdroid-android:6.1.20")

    // Tests only (not in the app): every screen is drawn on the PC with Robolectric,
    // in every state (no watch, no data, no fix, fix, recorded signals) and must not crash.
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.robolectric:robolectric:4.14.1")
    testImplementation(composeBom)
    testImplementation("androidx.compose.ui:ui-test-junit4")
    debugImplementation("androidx.compose.ui:ui-test-manifest")   // test activity, debug builds only
}

// The screen tests run on the debug build (it carries the test activity they need);
// running the same tests again against the release build adds nothing.
androidComponents {
    beforeVariants(selector().withBuildType("release")) { it.enableUnitTest = false }
}
