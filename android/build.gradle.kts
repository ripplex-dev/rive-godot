buildscript {
    dependencies { classpath("org.jetbrains.kotlin:kotlin-gradle-plugin:2.4.21") }
}
plugins { id("com.android.application") version "9.4.1" }
layout.buildDirectory.set(file("../build/apk"))
android {
    namespace = "dev.riveatlas.sample"
    compileSdk = 37
    defaultConfig {
        applicationId = "dev.riveatlas.sample"
        versionCode = 1
        versionName = "0.1"
        minSdk = 28
        targetSdk = 36
        ndk { abiFilters += "arm64-v8a" }
    }
    sourceSets["main"].apply {
        assets.srcDir("../build/assets")
        jniLibs.srcDir("../build/libs")
    }
    androidResources {
        ignoreAssetsPattern = "!.svn:!.git:!CVS"
        noCompress += listOf("tscn", "gd", "godot", "riv", "cfg", "gdextension")
    }
}
dependencies {
    implementation("androidx.fragment:fragment:1.3.6")
    implementation("androidx.activity:activity:1.13.0")
    implementation("androidx.documentfile:documentfile:1.0.0")
    implementation(files("../build/atlas-v2/godot.aar"))
}
