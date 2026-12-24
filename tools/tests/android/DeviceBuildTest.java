package io.github.qilin1066.apb;

import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;

// The Android build's decisions that need no Android (tools/tests/android/run.sh).
final class DeviceBuildTest {
    private static void check(String what, boolean ok) {
        if (!ok) throw new AssertionError(what);
    }

    public static void main(String[] arguments) throws Exception {
        check("eight cores, much memory", DeviceBuild.compileJobs(12L << 30, 8, 20) == 6);
        check("held by the memory", DeviceBuild.compileJobs(3L << 30, 8, 20) == 2);
        check("one at least", DeviceBuild.compileJobs(100 << 20, 2, 20) == 1);
        check("no more than the files", DeviceBuild.compileJobs(12L << 30, 8, 3) == 3);

        check("room enough", DeviceBuild.shortfall(2L << 30, 1L << 30, "It needs") == null);
        check("room not known", DeviceBuild.shortfall(0, 1L << 30, "It needs") == null);
        check("too little", DeviceBuild.shortfall(512L << 20, 1L << 30, "It needs")
            .equals("It needs 1024 MB of free space on this device, and 512 MB are free. Free some, then try again."));

        // A compiled file's name changes with everything that goes into it, and only with that.
        Path generated = Files.createDirectories(new File(arguments[0]).toPath());
        Path source = generated.resolve("a.cpp"), header = generated.resolve("lifted.hpp");
        Files.writeString(source, "int a;");
        Files.writeString(header, "// one");
        byte[] common = DeviceBuild.commonKey("app 1", generated);
        String name = DeviceBuild.objectName(common, "a.cpp", source);
        check("the same again", name.equals(DeviceBuild.objectName(DeviceBuild.commonKey("app 1", generated), "a.cpp", source)));
        check("another app", !name.equals(DeviceBuild.objectName(DeviceBuild.commonKey("app 2", generated), "a.cpp", source)));
        check("another file alike", !name.equals(DeviceBuild.objectName(common, "sound/a.cpp", source)));
        Files.writeString(source, "int b;");
        check("another source", !name.equals(DeviceBuild.objectName(common, "a.cpp", source)));
        Files.writeString(source, "int a;");
        Files.writeString(header, "// two");
        check("another header", !name.equals(DeviceBuild.objectName(DeviceBuild.commonKey("app 1", generated), "a.cpp", source)));

        check("Vulkan 1.3", VulkanSupport.enough(0x00403000) && !VulkanSupport.enough(0x00402000) && !VulkanSupport.enough(0));
        check("its name", VulkanSupport.status(0x00401000).equals("This device has Vulkan 1.1. The game needs Vulkan 1.3."));
        System.out.println("device build: as expected");
    }
}
