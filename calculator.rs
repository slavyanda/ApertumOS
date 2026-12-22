const UNIT: i64 = 1_000_000;
const LIMIT: i128 = 1_000_000_000 * UNIT as i128;

#[derive(Clone, Copy)]
struct Entry {
    formula: [u8; 48],
    answer: [u8; 32],
}

#[derive(Clone, Copy, PartialEq, Debug)]
enum Error {
    DivideByZero,
    TooLarge,
}

struct Calculator {
    value: i64,
    left: i64,
    places: i32,
    replace: bool,
    error: Option<Error>,
    negative: bool,
    op: u8,
    history: [Entry; 5],
}

impl Calculator {
    const fn new() -> Self {
        Self {
            value: 0,
            left: 0,
            places: -1,
            replace: false,
            error: None,
            negative: false,
            op: 0,
            history: [Entry {
                formula: [0; 48],
                answer: [0; 32],
            }; 5],
        }
    }

    fn begin_entry(&mut self) {
        self.value = 0;
        self.places = -1;
        self.replace = false;
        self.negative = false;
    }

    fn digit(&mut self, c: u8) {
        if self.replace {
            self.begin_entry();
        }
        if c == b'.' {
            self.places = self.places.max(0);
            return;
        }
        let digit = i64::from(c - b'0') * if self.negative { -1 } else { 1 };
        if self.places < 0 {
            if self.value.abs() < 100_000_000 * UNIT {
                self.value = self.value * 10 + digit * UNIT;
            }
        } else if self.places < 6 {
            self.places += 1;
            self.value += digit * 10_i64.pow(6 - self.places as u32);
        }
    }

    fn backspace(&mut self) {
        if self.replace {
            return;
        }
        if self.places < 0 {
            self.value = self.value / (10 * UNIT) * UNIT;
        } else {
            self.places -= 1;
            if self.places >= 0 {
                let scale = 10_i64.pow(6 - self.places as u32);
                self.value = self.value / scale * scale;
            }
        }
    }

    fn record(&mut self, answer: i64) {
        self.history.copy_within(..4, 1);
        let entry = &mut self.history[0];
        let end = format_value(&mut entry.formula, self.left, -1, false);
        entry.formula[end..end + 3].copy_from_slice(&[b' ', self.op, b' ']);
        format_value(&mut entry.formula[end + 3..], self.value, -1, false);
        format_value(&mut entry.answer, answer, -1, false);
    }

    fn operator(&mut self, c: u8) -> Result<(), Error> {
        if self.op != 0 && self.replace && c != b'=' {
            self.op = c;
            return Ok(());
        }
        if self.op != 0 {
            let a = i128::from(self.left);
            let b = i128::from(self.value);
            let unit = i128::from(UNIT);
            let result = match self.op {
                b'+' => rounded(a + b, 1),
                b'-' => rounded(a - b, 1),
                b'*' => rounded(a * b, unit),
                b'/' if b == 0 => return Err(Error::DivideByZero),
                b'/' => rounded(a * unit, b),
                _ => unreachable!(),
            }?;
            self.record(result);
            self.value = result;
        }
        self.negative = self.value < 0;
        self.left = self.value;
        self.op = if c == b'=' { 0 } else { c };
        self.replace = true;
        self.places = -1;
        Ok(())
    }

    fn percent(&mut self) -> Result<(), Error> {
        let value = i128::from(self.value);
        self.value = if matches!(self.op, b'+' | b'-') {
            rounded(value * i128::from(self.left), 100 * i128::from(UNIT))?
        } else {
            rounded(value, 100)?
        };
        self.negative = self.value < 0;
        self.places = -1;
        self.replace = self.op == 0;
        Ok(())
    }

    fn input(&mut self, c: u8) {
        if matches!(c, b'c' | b'C') {
            *self = Self::new();
            return;
        }
        if self.error.is_some() {
            if !c.is_ascii_digit() {
                return;
            }
            *self = Self::new();
        }
        self.error = match c {
            b'0'..=b'9' | b'.' => {
                self.digit(c);
                None
            }
            b',' => {
                self.digit(b'.');
                None
            }
            b'<' => {
                self.backspace();
                None
            }
            b'~' => {
                if self.replace && self.op != 0 {
                    self.begin_entry();
                }
                self.negative = !self.negative;
                self.value = -self.value;
                None
            }
            b'%' => self.percent().err(),
            b'x' | b'X' => self.operator(b'*').err(),
            b'+' | b'-' | b'*' | b'/' | b'=' => self.operator(c).err(),
            _ => None,
        };
    }
}

fn rounded(numerator: i128, denominator: i128) -> Result<i64, Error> {
    let mut value = numerator / denominator;
    if (numerator % denominator).abs() * 2 >= denominator.abs() {
        value += numerator.signum() * denominator.signum();
    }
    if value.abs() >= LIMIT {
        return Err(Error::TooLarge);
    }
    Ok(value as i64)
}

fn format_value(out: &mut [u8], value: i64, places: i32, negative_zero: bool) -> usize {
    let mut used = 0;
    if value < 0 || (value == 0 && negative_zero) {
        out[used] = b'-';
        used += 1;
    }
    let value = value.abs();
    let mut integer = value / UNIT;
    let mut digits = [0; 9];
    let mut first = digits.len();
    loop {
        first -= 1;
        digits[first] = b'0' + (integer % 10) as u8;
        integer /= 10;
        if integer == 0 {
            break;
        }
    }
    out[used..used + digits.len() - first].copy_from_slice(&digits[first..]);
    used += digits.len() - first;
    let fraction = value % UNIT;
    let mut remaining = places;
    if remaining < 0 {
        remaining = 6;
        let mut tail = fraction;
        while remaining != 0 && tail % 10 == 0 {
            remaining -= 1;
            tail /= 10;
        }
        if remaining == 0 {
            out[used] = 0;
            return used;
        }
    }
    out[used] = b'.';
    used += 1;
    let mut scale = UNIT / 10;
    for _ in 0..remaining {
        out[used] = b'0' + (fraction / scale % 10) as u8;
        used += 1;
        scale /= 10;
    }
    out[used] = 0;
    used
}

#[cfg(not(test))]
mod guest {
    use super::{Calculator, Error, format_value};
    use crate::ui::{self, Colors};
    use core::ffi::CStr;

    static mut CALC: Calculator = Calculator::new();

    fn draw(calc: &Calculator, x: i32, y: i32, colors: &Colors) {
        let mut out = [0; 32];
        let width = format_value(&mut out, calc.value, calc.places, calc.negative) as i32;
        ui::card(x, y, 370, 82, colors.ink);
        if calc.op != 0 {
            let mut left = [0; 32];
            format_value(&mut left, calc.left, -1, false);
            let end = ui::txt(x + 16, y + 8, colors.muted, cstr(&left));
            ui::txt(end + 10, y + 8, colors.mint, cstr(&[calc.op, 0]));
        }
        if let Some(error) = calc.error {
            let message = match error {
                Error::DivideByZero => c"Деление на ноль",
                Error::TooLarge => c"Число слишком велико",
            };
            ui::txt(x + 15, y + 40, 0xffac99, message);
        } else {
            ui::text(x + 350 - width * 18, y + 31, colors.white, cstr(&out), 2);
        }
        ui::txt(x + 393, y + 6, colors.mint, c"ИСТОРИЯ");
        if calc.history[0].formula[0] == 0 {
            ui::txt(x + 393, y + 46, colors.muted, c"Нет вычислений");
        }
        for (i, entry) in calc
            .history
            .iter()
            .take_while(|entry| entry.formula[0] != 0)
            .enumerate()
        {
            let mut clipped = [0; 21];
            let mut formula = cstr(&entry.formula);
            if formula.to_bytes().len() > 20 {
                clipped[..17].copy_from_slice(&entry.formula[..17]);
                clipped[17..20].copy_from_slice(b"...");
                formula = cstr(&clipped);
            }
            let row = y + 40 + i as i32 * 54;
            ui::txt(x + 393, row, colors.muted, formula);
            ui::txt(x + 393, row + 20, colors.white, cstr(&entry.answer));
        }
        ui::txt(x + 393, y + 316, colors.muted, c"C   Очистить");
    }

    fn cstr(bytes: &[u8]) -> &CStr {
        CStr::from_bytes_until_nul(bytes).unwrap_or(c"")
    }

    #[unsafe(no_mangle)]
    extern "win64" fn calcInput(c: u8) {
        // Only the desktop event loop calls the app. Drawing does not reenter it.
        let calc = unsafe { &mut *(&raw mut CALC) };
        calc.input(c);
    }

    #[unsafe(no_mangle)]
    extern "win64" fn calcWindow(x: i32, y: i32, click: i32, colors: &Colors) {
        const KEYS: &[u8; 20] = b"c<~/789*456-123+%0.=";
        const LABELS: [&CStr; 20] = [
            c"C", c"<", c"+/-", c"/", c"7", c"8", c"9", c"*", c"4", c"5", c"6", c"-", c"1", c"2",
            c"3", c"+", c"%", c"0", c".", c"=",
        ];
        let calc = unsafe { &mut *(&raw mut CALC) };
        if click == 0 {
            draw(calc, x, y, colors);
        }
        for (i, (&key, label)) in KEYS.iter().zip(LABELS).enumerate() {
            let u = x + (i % 4) as i32 * 94;
            let v = y + 94 + (i / 4) as i32 * 50;
            if click != 0 {
                if ui::hit(u, v, 88, 43) {
                    calc.input(key);
                    return;
                }
                continue;
            }
            let bg = if key == b'=' {
                colors.mint
            } else if ui::hit(u, v, 88, 43) {
                ui::mix(colors.light, colors.mint, 50)
            } else if i % 4 == 3 {
                colors.light
            } else {
                colors.ink
            };
            let fg = if key == b'=' {
                colors.ink
            } else if i < 3 {
                0xffbaaa
            } else if i % 4 == 3 {
                colors.mint
            } else {
                colors.white
            };
            ui::card(u, v, 88, 43, bg);
            let label_x = u + 44 - label.to_bytes().len() as i32 * 9 / 2;
            ui::txt(label_x, v + 12, fg, label);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn keys(calc: &mut Calculator, keys: &[u8]) {
        for &key in keys {
            calc.input(key);
        }
    }

    #[test]
    fn chains_in_entry_order_and_records_history() {
        let mut calc = Calculator::new();
        keys(&mut calc, b"2+3x4=");
        assert_eq!(calc.value, 20 * UNIT);
        assert!(calc.history[0].formula.starts_with(b"5 * 4\0"));
        assert!(calc.history[0].answer.starts_with(b"20\0"));
        assert!(calc.history[1].formula.starts_with(b"2 + 3\0"));
        keys(&mut calc, b"C200+10%=");
        assert_eq!(calc.value, 220 * UNIT);
    }

    #[test]
    fn rounds_to_six_places_and_recovers_from_errors() {
        let mut calc = Calculator::new();
        keys(&mut calc, b"~0.000001/2=");
        assert_eq!(calc.value, -1);
        keys(&mut calc, b"C1/0=");
        assert_eq!(calc.error, Some(Error::DivideByZero));
        keys(&mut calc, b"999999999+1=");
        assert_eq!(calc.error, Some(Error::TooLarge));
        keys(&mut calc, b"5,120<");
        let mut out = [0; 32];
        let len = format_value(&mut out, calc.value, calc.places, calc.negative);
        assert_eq!(&out[..=len], b"5.12\0");
    }
}
