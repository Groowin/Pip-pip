import java.net.URI
import java.security.MessageDigest
import java.util.Properties

plugins {
    id("com.android.application") version "8.13.2"
    id("org.jetbrains.kotlin.android") version "2.2.21"
    id("org.jetbrains.kotlin.plugin.compose") version "2.2.21"
}

// The release key stays with the owner: signing.properties (storeFile, storePassword, keyAlias, keyPassword)
// is never in the repository. Without it the release build is unsigned.
val signing = Properties().apply {
    val f = file(System.getenv("EDITH_SIGNING") ?: "signing.properties")
    if (f.exists()) f.inputStream().use { load(it) }
}

android {
    namespace = "kz.edith.app"
    compileSdk = 35

    defaultConfig {
        applicationId = "kz.edith.app"
        minSdk = 29
        targetSdk = 35
        versionCode = 3
        versionName = "1.2.0"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") }   // real phones
    }
    signingConfigs {
        if (signing.isNotEmpty()) create("release") {
            storeFile = file(signing.getProperty("storeFile"))
            storePassword = signing.getProperty("storePassword")
            keyAlias = signing.getProperty("keyAlias")
            keyPassword = signing.getProperty("keyPassword")
        }
    }
    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard.pro")
            signingConfig = signingConfigs.findByName("release")
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures { compose = true; buildConfig = true }
    testOptions { unitTests { isIncludeAndroidResources = true } }
    dependenciesInfo { includeInApk = false }
    packaging { jniLibs.useLegacyPackaging = true }   // compressed: updates are loaded again and again
    packaging { resources.excludes += "/META-INF/{AL2.0,LGPL2.1}" }
}

// sherpa-onnx (Apache-2.0) runs Edith's Kazakh voice on the phone. It is published only as a file, so it is
// fetched once and must be exactly this one.
val sherpa = "1.13.8"
val sherpaSha = "b22c3fc1b6a45666d28892bb2f7694beeb77a8362d7ebd77c1a5431ec9435471"
val sherpaAar = File(gradle.gradleUserHomeDir, "edith/sherpa-onnx-$sherpa.aar").apply {
    fun sha() = MessageDigest.getInstance("SHA-256").digest(readBytes()).joinToString("") { "%02x".format(it) }
    if (!exists() || sha() != sherpaSha) {
        parentFile.mkdirs()
        URI("https://github.com/k2-fsa/sherpa-onnx/releases/download/v$sherpa/sherpa-onnx-static-link-onnxruntime-$sherpa.aar").toURL().openStream().use { i -> outputStream().use { i.copyTo(it) } }
        check(sha() == sherpaSha) { "sherpa-onnx: not the expected file" }
    }
}

kotlin { compilerOptions { jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17) } }

dependencies {
    implementation(files(sherpaAar))
    implementation(platform("androidx.compose:compose-bom:2025.06.00"))
    implementation("androidx.activity:activity-compose:1.10.1")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.core:core-ktx:1.16.0")
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.robolectric:robolectric:4.14.1")
    testImplementation("androidx.compose.ui:ui-test-junit4")
    debugImplementation("androidx.compose.ui:ui-test-manifest")
}
