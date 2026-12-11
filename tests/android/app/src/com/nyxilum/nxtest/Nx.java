package com.nyxilum.nxtest;

// Міст до libnx.so (nxc --so --jni com/nyxilum/nxtest/Nx): args як argv nx - "nx", скрипт, аргументи скрипту.
// Повертає код виходу скрипту (від'ємний - помилка моста: -7 забагато аргументів, -12 нема пам'яті,
// -16 повторний виклик у тому самому процесі).
public final class Nx {
    static { System.loadLibrary("nx"); }
    public static native int run(String[] args);

    // виклики з nx (javaCall, крок 5.7): static String метод(String)
    static String echo(String s) { return "J[" + s.replace("\0", "<0>") + "]" + s.length(); }
    static String boom(String s) { throw new IllegalStateException("бум " + s); }
    static String again(String s) { return String.valueOf(run(new String[] {"nx"})); }
    static String nul(String s) { return null; }
}
