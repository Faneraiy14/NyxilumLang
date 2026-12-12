package com.nyxilum.nxtest;

// клас, який nx шукає сам (FindClass через javaCall("com/nyxilum/nxtest/Helper", ...))
public final class Helper {
    static String up(String s) { return s.toUpperCase(java.util.Locale.ROOT); }
}
