import java.nio.charset.StandardCharsets
import org.jetbrains.kotlin.gradle.dsl.JvmTarget

buildscript {
  repositories {
    gradlePluginPortal()
    google()
    mavenCentral()
  }
  dependencies {
    classpath(libs.plugin.kotlin.gradle)
    classpath(libs.plugin.kotlinx.benchmark)
    classpath(libs.plugin.jmhreport)
    classpath(libs.plugin.download)
  }
}

allprojects {
  repositories {
    google()
    mavenCentral()
  }
}

// Java 8 bytecode, whichever JDK runs the build.
subprojects {
  tasks.withType<org.jetbrains.kotlin.gradle.tasks.KotlinJvmCompile>().configureEach {
    compilerOptions.jvmTarget.set(JvmTarget.JVM_1_8)
  }
}

allprojects {
  tasks.withType<JavaCompile>().configureEach {
    options.encoding = StandardCharsets.UTF_8.toString()
    sourceCompatibility = JavaVersion.VERSION_1_8.toString()
    targetCompatibility = JavaVersion.VERSION_1_8.toString()
  }
}
