package dev.mosaico.companion;

import java.util.regex.Matcher;
import java.util.regex.Pattern;

final class PhotoShareAddress {
    private static final Pattern GALLERY = Pattern.compile(
            "http://((?:[0-9]{1,3}\\.){3}[0-9]{1,3}):8080/s/[0-9a-f]{32}/");

    static String parse(String input) {
        String value = input.trim();
        Matcher match = GALLERY.matcher(value);
        if (!match.matches()) return null;

        String[] octets = match.group(1).split("\\.");
        for (String octet : octets) {
            int number = Integer.parseInt(octet);
            if (number > 255 || !Integer.toString(number).equals(octet)) return null;
        }
        int first = Integer.parseInt(octets[0]);
        return first >= 1 && first <= 223 && first != 127 ? value : null;
    }
}
