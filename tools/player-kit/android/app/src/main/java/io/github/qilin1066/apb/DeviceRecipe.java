package io.github.qilin1066.apb;

import android.content.Context;
import java.io.File;
import java.io.IOException;
import java.nio.file.Path;
import java.util.List;

final class DeviceRecipe {
    private DeviceRecipe() {}

    static File input(Context context) { return LauncherActivity.gameFolder(context); }
    static File identityFile(Context context) { return input(context); }
    static List<String> compilerFlags() { return List.of(); }

    static void checkDisc(Context context, Path work, File roms) throws IOException, InterruptedException {
        DeviceBuild.run(context, work, "ROM check", List.of(DeviceBuild.tool(context, "qilin_lift").getPath(),
            "identify", roms.getPath(), "--json"));
    }

    static void generate(Context context, File roms, Path kit, Path stage, Path output)
            throws IOException, InterruptedException {
        String tool = DeviceBuild.tool(context, "qilin_lift").getPath();
        DeviceBuild.run(context, stage, "Main CPU recompiler",
            List.of(tool, "lift", roms.getPath(), "--out", output.toString()));
        DeviceBuild.run(context, stage, "Sound CPU recompiler",
            List.of(tool, "lift", roms.getPath(), "--cpu", "sound", "--out", output.resolve("sound").toString()));
    }
}
