struct Game {
    lights: bool,
    turns: i32,
    first: Option<usize>,
    second: Option<usize>,
    focus: usize,
    bits: u32,
    deck: [u8; 16],
}

impl Game {
    const fn new() -> Self {
        Self {
            lights: false,
            turns: 0,
            first: None,
            second: None,
            focus: 0,
            bits: 0,
            deck: [0; 16],
        }
    }

    fn side(&self) -> usize {
        if self.lights { 5 } else { 4 }
    }

    fn cross(i: usize) -> u32 {
        let bit = 1u32 << i;
        let left = if i % 5 > 0 { bit >> 1 } else { 0 };
        let right = if i % 5 < 4 { bit << 1 } else { 0 };
        bit | left | right | (bit >> 5) | ((bit << 5) & 0x1ffffff)
    }

    fn reset(&mut self, lights: bool, mut random: impl FnMut() -> u32) {
        *self = Self::new();
        self.lights = lights;
        for i in 0..self.deck.len() {
            let j = random() as usize % (i + 1);
            self.deck[i] = self.deck[j];
            self.deck[j] = (i / 2) as u8;
        }
        if lights {
            // Generate a solvable board by applying legal moves to the solved board.
            while self.bits == 0 {
                for _ in 0..9 {
                    self.bits ^= Self::cross(random() as usize % 25);
                }
            }
        }
    }

    fn won(&self) -> bool {
        self.bits == if self.lights { 0 } else { 0xffff }
    }

    fn play(&mut self, i: usize) {
        if self.won() {
            return;
        }
        self.focus = i;
        if self.lights {
            self.bits ^= Self::cross(i);
            self.turns += 1;
            return;
        }
        if self.bits & (1 << i) != 0 {
            return;
        }
        if self.second.take().is_some() {
            self.first = None;
        }
        match self.first {
            None => self.first = Some(i),
            Some(first) if i == first => {}
            Some(first) => {
                self.turns += 1;
                if self.deck[i] == self.deck[first] {
                    self.bits |= (1 << i) | (1 << first);
                    self.first = None;
                } else {
                    self.second = Some(i);
                }
            }
        }
    }

    fn key(&mut self, key: i32, c: u8, random: impl FnMut() -> u32) {
        match c {
            b'r' => self.reset(self.lights, random),
            b'1' | b'2' => self.reset(c == b'2', random),
            _ => {}
        }
        let side = self.side() as i32;
        let movement = match key {
            75 => -1,
            77 => 1,
            72 => -side,
            80 => side,
            _ => 0,
        };
        self.focus = (self.focus as i32 + movement).clamp(0, side * side - 1) as usize;
        if key == 28 || c == b' ' {
            self.play(self.focus);
        }
    }
}

#[cfg(not(test))]
mod guest {
    use super::Game;
    use crate::ui::{self, Colors};

    static mut GAME: Game = Game::new();

    #[unsafe(no_mangle)]
    extern "win64" fn gamesReset() {
        // The guest event loop is the only caller; none of the C UI calls reenter Games.
        let game = unsafe { &mut *(&raw mut GAME) };
        game.reset(game.lights, ui::random);
    }

    #[unsafe(no_mangle)]
    extern "win64" fn gamesKey(key: i32, c: u8) {
        let game = unsafe { &mut *(&raw mut GAME) };
        game.key(key, c, ui::random);
    }

    #[unsafe(no_mangle)]
    extern "win64" fn gamesWindow(x: i32, y: i32, click: i32, colors: &Colors) {
        let game = unsafe { &mut *(&raw mut GAME) };
        if click != 0 {
            if ui::hit(x + 348, y, 105, 34) {
                game.reset(false, ui::random);
            } else if ui::hit(x + 461, y, 112, 34) {
                game.reset(true, ui::random);
            } else if ui::hit(x + 348, y + 275, 222, 34) {
                game.reset(game.lights, ui::random);
            }
        } else {
            ui::button(x + 348, y, 105, c"Пары", !game.lights);
            ui::button(x + 461, y, 112, c"Огни", game.lights);
            let (goal, line1, line2) = if game.lights {
                (
                    c"Погасите все огни",
                    c"Клик меняет клетку",
                    c"и четырёх соседей.",
                )
            } else {
                (
                    c"Найдите все пары",
                    c"Открывайте карточки",
                    c"по две за ход.",
                )
            };
            ui::txt(x + 348, y + 63, colors.mint, goal);
            ui::txt(x + 348, y + 95, colors.white, line1);
            ui::txt(x + 348, y + 118, colors.white, line2);
            ui::txt(x + 348, y + 160, colors.muted, c"Стрелки и Enter");
            let end = ui::txt(x + 348, y + 196, colors.white, c"Ходов   ");
            ui::number(end, y + 196, colors.mint, game.turns, 1);
            if game.won() {
                ui::txt(x + 348, y + 231, colors.mint, c"Победа!");
            }
            ui::button(x + 348, y + 275, 222, c"R   Новая игра", true);
        }

        const PAIRS: [u32; 8] = [
            0xffc882, 0xa6e6ff, 0xd7b4ff, 0xffadc3, 0x93efcb, 0xe3f68e, 0x98baff, 0xff9f81,
        ];
        let n = game.side();
        let side = 320 / n as i32;
        let w = side - 6;
        for i in 0..n * n {
            let u = x + (i % n) as i32 * side;
            let v = y + (i / n) as i32 * side;
            let hit = ui::hit(u, v, w, w);
            if click != 0 {
                if hit {
                    game.play(i);
                }
                continue;
            }
            if hit || game.focus == i {
                ui::card(u - 2, v - 2, w + 4, w + 4, colors.mint);
            }
            let show = game.bits & (1 << i) != 0;
            if game.lights {
                ui::card(u, v, w, w, if show { 0xffcd72 } else { colors.light });
                let center = if show { 0xfff5cc } else { colors.ink };
                ui::glass(u + 21, v + 21, 16, 8, center);
            } else if show || game.first == Some(i) || game.second == Some(i) {
                let pair = game.deck[i];
                ui::card(u, v, w, w, PAIRS[pair as usize]);
                ui::number(u + 28, v + 18, colors.ink, i32::from(pair) + 1, 2);
            } else {
                ui::card(u, v, w, w, colors.light);
                ui::text(u + 28, v + 18, colors.muted, c"?", 2);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn matches_pairs_and_clears_a_miss_on_the_next_pick() {
        let mut game = Game::new();
        game.reset(false, || 0);
        let first = game.deck[0];
        let other = game.deck.iter().position(|&pair| pair != first).unwrap();
        let matching = (1..16).find(|&i| game.deck[i] == first).unwrap();
        game.key(28, 0, || 0);
        game.play(other);
        assert_eq!(
            (game.first, game.second, game.turns),
            (Some(0), Some(other), 1)
        );
        game.play(matching);
        game.play(0);
        assert_eq!(game.bits, (1 << matching) | 1);
        assert_eq!(game.turns, 2);
    }

    #[test]
    fn lights_starts_solvable_and_selects_with_the_keyboard() {
        let mut game = Game::new();
        game.key(0, b'2', || 0);
        assert_eq!(game.side(), 5);
        assert_eq!(game.bits, 0b100011);
        game.key(28, 0, || 0);
        assert!(game.won());
        game.key(77, 0, || 0);
        assert_eq!(game.focus, 1);
        assert_eq!(game.turns, 1);
    }
}
