package org.levimc.launcher.ui.widget;

import android.content.Context;
import android.text.Editable;
import android.text.Spanned;
import android.text.TextWatcher;
import android.text.style.ForegroundColorSpan;
import android.widget.EditText;

import androidx.core.content.ContextCompat;

import org.levimc.launcher.R;
import org.levimc.launcher.core.explorer.ExplorerRepository;

import java.util.regex.Matcher;
import java.util.regex.Pattern;

public final class SyntaxHighlighter {
    private static final int MAX_CHARS = 60000;

    private static final Pattern JSON_KEY = Pattern.compile("\"(?:\\\\.|[^\"\\\\])*\"(?=\\s*:)");
    private static final Pattern STRING_DOUBLE = Pattern.compile("\"(?:\\\\.|[^\"\\\\])*\"");
    private static final Pattern STRING_SINGLE = Pattern.compile("'(?:\\\\.|[^'\\\\])*'");
    private static final Pattern NUMBER = Pattern.compile("(?<![\\w.])-?\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?");
    private static final Pattern LITERAL = Pattern.compile("(?<![\\w\"])(?:true|false|null)(?![\\w\"])");

    private static final Pattern XML_COMMENT = Pattern.compile("<!--[\\s\\S]*?-->");
    private static final Pattern XML_TAG = Pattern.compile("</?[A-Za-z_][\\w.:-]*");
    private static final Pattern XML_ATTR = Pattern.compile("[A-Za-z_][\\w.:-]*(?=\\s*=)");

    private static final Pattern LINE_HASH_COMMENT = Pattern.compile("(?m)(?:^|(?<=[\\s;]))#[^\\n]*");
    private static final Pattern LINE_SEMI_COMMENT = Pattern.compile("(?m)^[ \\t]*[;!][^\\n]*");
    private static final Pattern KEY_BEFORE_ASSIGN = Pattern.compile("(?m)^[ \\t]*([\\w.\\-]+)(?=\\s*[=:])");
    private static final Pattern YAML_KEY = Pattern.compile("(?m)^[ \\t]*(?:- )?([\\w.\\-]+)(?=\\s*:)");

    private static final Pattern SLASH_COMMENT = Pattern.compile("(?m)//[^\\n]*|/\\*[\\s\\S]*?\\*/");
    private static final Pattern KEYWORDS = Pattern.compile(
            "\\b(?:public|private|protected|static|final|class|interface|enum|void|int|long|float|double|boolean|char|byte|short|new|return|if|else|for|while|do|switch|case|break|continue|try|catch|finally|throw|throws|import|package|extends|implements|this|super|null|true|false|function|local|end|then|elif|nil|const|let|var|def|from|as|with|lambda|async|await|yield|export|default|using|namespace|struct|typedef)\\b");

    private SyntaxHighlighter() {
    }

    public static void attach(EditText field, String fileName) {
        Family family = Family.of(ExplorerRepository.extensionOf(fileName == null ? "" : fileName));
        if (family == Family.PLAIN) return;
        Palette palette = Palette.of(field.getContext());
        Guard guard = new Guard();
        field.addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence text, int start, int count, int after) {
            }

            @Override
            public void onTextChanged(CharSequence text, int start, int before, int count) {
            }

            @Override
            public void afterTextChanged(Editable editable) {
                if (guard.busy) return;
                guard.busy = true;
                try {
                    paint(editable, family, palette);
                } finally {
                    guard.busy = false;
                }
            }
        });
        guard.busy = true;
        try {
            paint(field.getText(), family, palette);
        } finally {
            guard.busy = false;
        }
    }

    private static void paint(Editable text, Family family, Palette palette) {
        if (text == null) return;
        clear(text);
        int length = text.length();
        if (length == 0 || length > MAX_CHARS) return;
        String body = text.toString();
        switch (family) {
            case JSON:
                mark(text, JSON_KEY, body, palette.key);
                mark(text, STRING_DOUBLE, body, palette.string);
                mark(text, NUMBER, body, palette.number);
                mark(text, LITERAL, body, palette.keyword);
                break;
            case XML:
                mark(text, STRING_DOUBLE, body, palette.string);
                mark(text, STRING_SINGLE, body, palette.string);
                mark(text, XML_ATTR, body, palette.attr);
                mark(text, XML_TAG, body, palette.tag);
                mark(text, XML_COMMENT, body, palette.comment);
                break;
            case PROPERTIES:
                mark(text, LINE_HASH_COMMENT, body, palette.comment);
                mark(text, LINE_SEMI_COMMENT, body, palette.comment);
                mark(text, KEY_BEFORE_ASSIGN, body, palette.key);
                mark(text, STRING_DOUBLE, body, palette.string);
                mark(text, STRING_SINGLE, body, palette.string);
                mark(text, NUMBER, body, palette.number);
                break;
            case YAML:
                mark(text, LINE_HASH_COMMENT, body, palette.comment);
                mark(text, YAML_KEY, body, palette.key);
                mark(text, STRING_DOUBLE, body, palette.string);
                mark(text, STRING_SINGLE, body, palette.string);
                mark(text, NUMBER, body, palette.number);
                mark(text, LITERAL, body, palette.keyword);
                break;
            case CODE:
                mark(text, STRING_DOUBLE, body, palette.string);
                mark(text, STRING_SINGLE, body, palette.string);
                mark(text, NUMBER, body, palette.number);
                mark(text, KEYWORDS, body, palette.keyword);
                mark(text, SLASH_COMMENT, body, palette.comment);
                break;
            default:
                break;
        }
    }

    private static void mark(Editable text, Pattern pattern, String body, int color) {
        Matcher matcher = pattern.matcher(body);
        while (matcher.find()) {
            int start = matcher.start();
            int end = matcher.end();
            if (start < 0 || end <= start || end > text.length()) continue;
            text.setSpan(new ForegroundColorSpan(color), start, end,
                    Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        }
    }

    private static void clear(Editable text) {
        ForegroundColorSpan[] spans = text.getSpans(0, text.length(), ForegroundColorSpan.class);
        for (ForegroundColorSpan span : spans) text.removeSpan(span);
    }

    private static final class Guard {
        boolean busy;
    }

    private enum Family {
        JSON, XML, PROPERTIES, YAML, CODE, PLAIN;

        static Family of(String extension) {
            switch (extension) {
                case "json":
                case "lang":
                    return JSON;
                case "xml":
                    return XML;
                case "properties":
                case "ini":
                case "cfg":
                case "conf":
                case "toml":
                    return PROPERTIES;
                case "yaml":
                case "yml":
                    return YAML;
                case "lua":
                case "js":
                case "java":
                case "kt":
                case "sh":
                case "bat":
                case "ps1":
                    return CODE;
                case "txt":
                case "md":
                case "log":
                case "csv":
                    return PLAIN;
                default:
                    return PLAIN;
            }
        }
    }

    private static final class Palette {
        final int key;
        final int string;
        final int number;
        final int keyword;
        final int comment;
        final int tag;
        final int attr;

        private Palette(int key, int string, int number, int keyword, int comment, int tag, int attr) {
            this.key = key;
            this.string = string;
            this.number = number;
            this.keyword = keyword;
            this.comment = comment;
            this.tag = tag;
            this.attr = attr;
        }

        static Palette of(Context context) {
            return new Palette(
                    ContextCompat.getColor(context, R.color.syntax_key),
                    ContextCompat.getColor(context, R.color.syntax_string),
                    ContextCompat.getColor(context, R.color.syntax_number),
                    ContextCompat.getColor(context, R.color.syntax_keyword),
                    ContextCompat.getColor(context, R.color.syntax_comment),
                    ContextCompat.getColor(context, R.color.syntax_tag),
                    ContextCompat.getColor(context, R.color.syntax_attr));
        }
    }
}
