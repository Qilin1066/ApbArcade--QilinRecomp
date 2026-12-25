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
        try {
            DeviceBuild.runAgain(context, work, "ROM check", List.of(DeviceBuild.tool(context, "qilin_lift").getPath(),
                "identify", roms.getPath(), "--json"), () -> {});
        } catch (IOException e) {
            // What is wrong with the folder, in identify's words (a file missing, another revision, a
            // zip still to unpack), where the message was only "ROM check failed (2). See the build log."
            String reason = DeviceBuild.lastIdentifyMessage(context);
            if (reason != null && !reason.isEmpty()) throw new IOException(reason, e);
            throw e;
        }
    }

    static void generate(Context context, File roms, Path kit, Path stage, Path output)
            throws IOException, InterruptedException {
        String tool = DeviceBuild.tool(context, "qilin_lift").getPath();
        DeviceBuild.runAgain(context, stage, "Main CPU recompiler",
            List.of(tool, "lift", roms.getPath(), "--out", output.toString()), () -> DeviceBuild.emptyFolder(output));
        DeviceBuild.runAgain(context, stage, "Sound CPU recompiler",
            List.of(tool, "lift", roms.getPath(), "--cpu", "sound", "--out", output.resolve("sound").toString()),
            () -> DeviceBuild.emptyFolder(output.resolve("sound")));
    }
}
