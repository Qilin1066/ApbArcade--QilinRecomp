package io.github.qilin1066.apb;

// The Android build's decisions that need no Android (tools/tests/android/run.sh).
final class DeviceBuildTest {
    private static void check(String what, boolean ok) {
        if (!ok) throw new AssertionError(what);
    }

    public static void main(String[] arguments) throws Exception {
        check("room enough", DeviceBuild.shortfall(2L << 30, 1L << 30, "It needs") == null);
        check("room not known", DeviceBuild.shortfall(0, 1L << 30, "It needs") == null);
        check("too little", DeviceBuild.shortfall(512L << 20, 1L << 30, "It needs")
            .equals("It needs 1024 MB of free space on this device, and 512 MB are free. Free some, then try again."));

        check("Vulkan 1.3", VulkanSupport.enough(0x00403000) && !VulkanSupport.enough(0x00402000) && !VulkanSupport.enough(0));
        check("its name", VulkanSupport.status(0x00401000).equals("This device has Vulkan 1.1. The game needs Vulkan 1.3."));
        System.out.println("device build: as expected");
    }
}
