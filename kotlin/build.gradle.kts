import java.nio.charset.StandardCharsets
import org.jetbrains.kotlin.gradle.dsl.JvmDefaultMode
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

subprojects {
  tasks.withType<org.jetbrains.kotlin.gradle.tasks.KotlinCompilationTask<*>>().configureEach {
    // https://kotlinlang.org/docs/whatsnew13.html#progressive-mode
    compilerOptions.progressiveMode.set(true)
  }

  tasks.withType<org.jetbrains.kotlin.gradle.tasks.KotlinJvmCompile>().configureEach {
    compilerOptions {
      jvmTarget.set(JvmTarget.JVM_1_8)
      jvmDefault.set(JvmDefaultMode.NO_COMPATIBILITY)
    }
  }
}

allprojects {
  tasks.withType<JavaCompile>().configureEach {
    options.encoding = StandardCharsets.UTF_8.toString()
    sourceCompatibility = JavaVersion.VERSION_1_8.toString()
    targetCompatibility = JavaVersion.VERSION_1_8.toString()
  }
}
