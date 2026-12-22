#![cfg_attr(not(test), no_std)]

#[cfg(not(test))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo<'_>) -> ! {
    loop {
        core::hint::spin_loop();
    }
}

fn space(byte: u8) -> bool {
    matches!(byte, b' ' | b'\t' | b'\r' | b'\n' | b'\x0c')
}

fn starts(input: &[u8], prefix: &[u8]) -> bool {
    input
        .get(..prefix.len())
        .is_some_and(|head| head.eq_ignore_ascii_case(prefix))
}

fn tag_name(input: &[u8], name: &[u8]) -> bool {
    starts(input, name)
        && input
            .get(name.len())
            .is_none_or(|&byte| matches!(byte, b'>' | b'/') || space(byte))
}

fn tag_end(input: &[u8]) -> usize {
    let mut quote = None;
    for (i, &byte) in input.iter().enumerate() {
        match quote {
            Some(open) if byte == open => quote = None,
            None if matches!(byte, b'\'' | b'"') => quote = Some(byte),
            None if byte == b'>' => return i + 1,
            _ => {}
        }
    }
    input.len()
}

fn tag(input: &[u8], separator: &mut u8) -> usize {
    if let Some(comment) = input.strip_prefix(b"<!--") {
        return comment
            .windows(3)
            .position(|part| part == b"-->")
            .map_or(input.len(), |i| i + 7);
    }
    let closing = input.get(1) == Some(&b'/');
    let start = 1 + usize::from(closing);
    if !input.get(start).is_some_and(u8::is_ascii_alphabetic) && input.get(1) != Some(&b'!') {
        return 0;
    }
    let end = tag_end(input);
    let name = &input[start..end];
    if !closing {
        for hidden in [b"script".as_slice(), b"style", b"title"] {
            if tag_name(name, hidden) {
                for (offset, start) in input[end..].windows(3).enumerate() {
                    if start.starts_with(b"</") && tag_name(&input[end + offset + 2..], hidden) {
                        let close = end + offset;
                        return close + tag_end(&input[close..]);
                    }
                }
                return input.len();
            }
        }
    }
    let blocks: &[&[u8]] = &[
        b"br", b"p", b"div", b"li", b"tr", b"h1", b"h2", b"h3", b"h4", b"h5", b"h6",
        b"pre", b"section",
    ];
    if blocks.iter().any(|block| tag_name(name, block)) {
        *separator = b'\n';
    }
    end
}

// ponytail: fixed-column text view; add HTML layout when pages need styling or links.
fn render(out: &mut [u8], mut input: &[u8], cols: usize, html: bool) -> usize {
    let Some(first) = out.first_mut() else {
        return 0;
    };
    *first = 0;
    // At most one byte per input byte plus a newline per full column.
    if cols == 0 || input.len() >= out.len() || input.len() / cols >= out.len() - input.len() {
        return 0;
    }

    let mut used = 0;
    let mut col = 0;
    let mut separator = 0;
    while let Some((&byte, rest)) = input.split_first() {
        if html && byte == b'<' {
            let skip = tag(input, &mut separator);
            if skip != 0 {
                input = &input[skip..];
                continue;
            }
        }
        input = rest;
        let mut byte = byte;
        if html && byte == b'&' {
            let entities: &[(&[u8], u8)] = &[
                (b"amp;", b'&'),
                (b"lt;", b'<'),
                (b"gt;", b'>'),
                (b"quot;", b'"'),
                (b"apos;", b'\''),
                (b"#39;", b'\''),
                (b"nbsp;", b' '),
            ];
            for &(entity, decoded) in entities {
                if starts(input, entity) {
                    byte = decoded;
                    input = &input[entity.len()..];
                    break;
                }
            }
        }
        if html && space(byte) {
            if separator == 0 {
                separator = b' ';
            }
            continue;
        }
        if !html && byte == b'\r' {
            byte = b'\n';
            input = input.strip_prefix(b"\n").unwrap_or(input);
        }
        if byte == b'\t' {
            byte = b' ';
        }
        if separator != 0 && col != 0 {
            if separator == b'\n' || col == cols {
                out[used] = b'\n';
                col = 0;
            } else {
                out[used] = b' ';
                col += 1;
            }
            used += 1;
        }
        separator = 0;
        if byte != b'\n' && col == cols {
            out[used] = b'\n';
            used += 1;
            col = 0;
        }
        if matches!(byte, 128..=244) {
            match (byte, input.first()) {
                (208, Some(129 | 144..=191)) | (209, Some(128..=143 | 145)) => {
                    out[used] = byte;
                    used += 1;
                    byte = input[0];
                    input = &input[1..];
                }
                _ => {
                    let trailing = match byte {
                        240..=244 => 3,
                        224..=239 => 2,
                        194..=223 => 1,
                        _ => 0,
                    };
                    let skip = input
                        .iter()
                        .take(trailing)
                        .take_while(|&&next| next & 192 == 128)
                        .count();
                    input = &input[skip..];
                    byte = b'?';
                }
            }
        } else if (byte < b' ' && byte != b'\n') || byte >= 127 {
            byte = b'?';
        }
        out[used] = byte;
        used += 1;
        col = if byte == b'\n' { 0 } else { col + 1 };
    }
    out[used] = 0;
    used
}

/// # Safety
/// `out` and `input` must be valid, non-null, non-overlapping byte buffers
/// for `capacity` and `size` bytes respectively.
#[cfg(not(test))]
#[unsafe(no_mangle)]
pub unsafe extern "win64" fn webText(
    out: *mut u8,
    capacity: u32,
    input: *const u8,
    size: u32,
    cols: u32,
    html: i32,
) -> u32 {
    // SAFETY: browserReceive passes its page array and the separate HTTP body.
    let out = unsafe { core::slice::from_raw_parts_mut(out, capacity as usize) };
    let input = unsafe { core::slice::from_raw_parts(input, size as usize) };
    render(out, input, cols as usize, html != 0) as u32
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn renders_html_and_plain_text() {
        let mut out = [0; 256];
        let html = concat!(
            "<title>Hidden</title><!-- hide --><DIV title='>'>Привет &amp; ",
            "hello</DIV><script>1 < 3</SCRIPT><p>&lt;there&gt;<br>world</p>"
        );
        let len = render(&mut out, html.as_bytes(), 62, true);
        assert_eq!(&out[..=len], "Привет & hello\n<there>\nworld\0".as_bytes());
        let len = render(&mut out, b"<p>&amp;\r\nnext\n", 62, false);
        assert_eq!(&out[..=len], b"<p>&amp;\nnext\n\0");
        let len = render(&mut out, &[b'a', 208], 62, true);
        assert_eq!(&out[..=len], b"a?\0");
    }

    #[test]
    fn wraps_at_the_response_limit() {
        const LIMIT: usize = 48 * 1024;
        let mut out = [0; LIMIT + LIMIT / 62 + 1];
        let len = render(&mut out, &[b'X'; LIMIT], 62, false);
        assert_eq!(out[62], b'\n');
        assert_eq!(out[len], 0);
        assert_eq!(len, LIMIT + (LIMIT - 1) / 62);
        assert_eq!(render(&mut out[..8], b"too much data", 62, false), 0);
        assert_eq!(out[0], 0);
    }
}
