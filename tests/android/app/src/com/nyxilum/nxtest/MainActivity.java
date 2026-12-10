package com.nyxilum.nxtest;

import android.app.Activity;
import android.os.Bundle;
import android.util.Log;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

// Тест 5.7: застосунок без Gradle кличе nx через JNI. Скрипт пише відповідь у файл (stdout у застосунку
// нікуди не йде), Java читає її й пише в logcat з міткою NXTEST - так перевіряє tests/android/apk_test.sh.
public class MainActivity extends Activity {
    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        TextView tv = new TextView(this);
        String res;
        try {
            File dir = getFilesDir();
            File script = new File(dir, "main.nx");
            File out = new File(dir, "out.txt");
            out.delete();
            String src = "func main() {\n"
                + "    var a = scriptArgs()\n"
                + "    var m = newMap()\n"
                + "    mapSet(m, \"привіт\", a[1])\n"
                + "    mapSet(m, \"сума\", 2 + 40)\n"
                + "    var w = spawn(func(x) { return x * 3 }, 14)\n"
                + "    mapSet(m, \"потік\", workerJoin(w, 5000))\n"
                + "    writeFile(a[0], toJson(m))\n"
                + "    exit(3)\n"
                + "}\n"
                + "main()\n";
            try (FileOutputStream f = new FileOutputStream(script)) { f.write(src.getBytes(StandardCharsets.UTF_8)); }
            int code = Nx.run(new String[] {"nx", script.getPath(), out.getPath(), "Ґанок"});
            String text = out.exists() ? new String(Files.readAllBytes(out.toPath()), StandardCharsets.UTF_8) : "(нема файлу)";
            int again = Nx.run(new String[] {"nx"});
            res = "code=" + code + " out=" + text + " again=" + again;
        } catch (Throwable t) {
            res = "ПОМИЛКА " + t;
        }
        Log.i("NXTEST", res);
        tv.setText(res);
        setContentView(tv);
    }
}
