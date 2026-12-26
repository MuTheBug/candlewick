plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "com.candlewick.app"
    compileSdk = 36
    ndkVersion = "27.2.12479018"

    defaultConfig {
        applicationId = "com.candlewick.app"
        minSdk = 28
        targetSdk = 36
        versionCode = 23
        versionName = "0.21.0"
        externalNativeBuild {
            cmake {
                cppFlags += listOf("-std=c++20", "-fexceptions", "-frtti")
                arguments += listOf("-DANDROID_STL=c++_shared")
            }
        }
        ndk {
            abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64")
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            // Signed with the debug key so the APK installs as is; use your own key for the Play Store.
            signingConfig = signingConfigs.getByName("debug")
        }
    }
    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures {
        compose = true
        buildConfig = true
    }
    packaging {
        resources.excludes += "/META-INF/{AL2.0,LGPL2.1}"
    }
    testOptions {
        unitTests {
            isIncludeAndroidResources = true
            all { test ->
                // Screenshot tests: -PhostNative=<dir with a desktop build of libcandlewick.so>
                // -Pmarket=<market data server>. Without them the screenshot test is skipped.
                providers.gradleProperty("hostNative").orNull?.let {
                    test.systemProperty("java.library.path", it)
                    test.environment("CANDLEWICK_BYBIT_REST", providers.gradleProperty("market").getOrElse("http://127.0.0.1:8099"))
                    test.environment("CANDLEWICK_BYBIT_WS", "ws://127.0.0.1:1/")
                    // The same server answers as Binance for the order-flow book's market-buy volumes.
                    for (host in listOf("REST", "ARCHIVE"))
                        test.environment("CANDLEWICK_BINANCE_$host", providers.gradleProperty("market").getOrElse("http://127.0.0.1:8099"))
                }
                // The VPS test: -PcwServer=<path to candlewick-server> (make server).
                providers.gradleProperty("cwServer").orNull?.let { test.systemProperty("cwServer", it) }
                test.systemProperty("roborazzi.test.record", "true")
                test.maxHeapSize = "3g"
                // A JVM loads the engine library into one test sandbox only: each test class gets its own JVM.
                test.forkEvery = 1
            }
        }
    }
}

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2025.10.01")
    implementation(composeBom)
    implementation("androidx.core:core-ktx:1.17.0")
    implementation("androidx.activity:activity-compose:1.11.0")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.9.4")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.9.4")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.ui:ui-graphics")
    implementation("androidx.compose.ui:ui-tooling-preview")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    implementation("com.squareup.okhttp3:okhttp:4.12.0")
    debugImplementation("androidx.compose.ui:ui-tooling")

    testImplementation("junit:junit:4.13.2")
    testImplementation("org.robolectric:robolectric:4.18.1")
    testImplementation("androidx.test.ext:junit:1.3.0")
    testImplementation("androidx.compose.ui:ui-test-junit4")
    testImplementation("io.github.takahirom.roborazzi:roborazzi:1.80.0")
    testImplementation("io.github.takahirom.roborazzi:roborazzi-compose:1.80.0")
    debugImplementation("androidx.compose.ui:ui-test-manifest")
}
