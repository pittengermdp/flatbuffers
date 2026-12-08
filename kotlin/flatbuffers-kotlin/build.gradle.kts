import javax.inject.Inject
import org.gradle.process.ExecOperations

plugins {
  kotlin("multiplatform")
  id("convention.publication")
}

val libName = "Flatbuffers"

group = "com.google.flatbuffers.kotlin"

version = "2.0.0-SNAPSHOT"

kotlin {
  explicitApi()
  jvm()
  js {
    browser { testTask { enabled = false } }
    binaries.executable()
  }
  macosArm64()
  iosArm64()
  iosSimulatorArm64()

  sourceSets {
    getByName("commonTest") {
      dependencies { implementation(kotlin("test")) }

      kotlin.srcDir("src/commonTest/generated/kotlin/")
    }
    getByName("jvmTest") {
      dependencies {
        implementation(kotlin("test-junit"))
        implementation("com.google.flatbuffers:flatbuffers-java:25.2.10")
      }
    }

    all { languageSettings.optIn("kotlin.ExperimentalUnsignedTypes") }
  }
}

// Use the default greeting
tasks.register<GenerateFBTestClasses>("generateFBTestClassesKt") {
  inputFiles.setFrom(
    "$rootDir/../tests/monster_test.fbs",
    "$rootDir/../tests/dictionary_lookup.fbs",
    // @todo Seems like nesting code generation is broken for all generators.
    // disabling test for now.
    //    "$rootDir/../tests/namespace_test/namespace_test1.fbs",
    //    "$rootDir/../tests/namespace_test/namespace_test2.fbs",
    "$rootDir/../tests/union_vector/union_vector.fbs",
    "$rootDir/../tests/optional_scalars.fbs",
  )
  includeFolder.set("$rootDir/../tests/include_test")
  outputFolder.set("${projectDir}/src/commonTest/generated/kotlin/")
  variant.set("kotlin-kmp")
}

tasks
  .matching { it.name.contains("compileKotlin") }
  .configureEach { dependsOn("generateFBTestClassesKt") }

fun String.intProperty() = findProperty(this).toString().toInt()

abstract class GenerateFBTestClasses : DefaultTask() {
  @get:InputFiles abstract val inputFiles: ConfigurableFileCollection

  @get:Input abstract val includeFolder: Property<String>

  @get:Input abstract val outputFolder: Property<String>

  @get:Input abstract val variant: Property<String>

  @get:Inject abstract val execOperations: ExecOperations

  init {
    includeFolder.set("")
  }

  @TaskAction
  fun compile() {
    val sources = inputFiles.asPath.split(":")
    val args = mutableListOf("flatc", "-o", outputFolder.get(), "--${variant.get()}")
    if (includeFolder.get().isNotEmpty()) {
      args.add("-I")
      args.add(includeFolder.get())
    }
    args.addAll(sources)
    println(args)
    print(execOperations.exec { commandLine(args) })
  }
}
