plugins {
    id("com.android.application")
}

android {
    namespace = "dev.eqapoxt.spike"
    compileSdk = 36
    buildToolsVersion = "36.0.0"
    defaultConfig {
        applicationId = "dev.eqapoxt.spike"
        minSdk = 33
        targetSdk = 36
        versionCode = 1
        versionName = "0.1"
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    // protocol/ICaptureHelper.aidl documents the hand-written Binder wire format.
    // The SDK's x86_64 aidl executable cannot run on the arm64 build host.
    buildFeatures { aidl = false }
    buildTypes { release { isMinifyEnabled = false } }
}

dependencies {
    implementation("dev.rikka.shizuku:api:13.1.5")
    implementation("dev.rikka.shizuku:provider:13.1.5")
    testImplementation("junit:junit:4.13.2")
}
