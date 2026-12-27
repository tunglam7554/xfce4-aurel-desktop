//! Format previews for a locale. Each value comes from a helper process running
//! under that locale, so the app's own locale is never changed.

use crate::pages::datetime_config::{self, ClockFormat, Prefs};
use std::collections::HashMap;
use std::process::Command;

fn run(locale: &str, program: &str, args: &[&str]) -> Option<String> {
    let out = Command::new(program).args(args).env("LC_ALL", locale).output().ok()?;
    out.status
        .success()
        .then(|| String::from_utf8_lossy(&out.stdout).trim().to_owned())
}

fn keywords(locale: &str, category: &str) -> HashMap<String, String> {
    run(locale, "locale", &["-k", category])
        .unwrap_or_default()
        .lines()
        .filter_map(|l| l.split_once('='))
        .map(|(k, v)| (k.to_owned(), v.trim_matches('"').to_owned()))
        .collect()
}

fn group(digits: &str, separator: &str) -> String {
    let mut out = String::new();
    for (i, c) in digits.chars().enumerate() {
        if i > 0 && (digits.len() - i) % 3 == 0 {
            out.push_str(separator);
        }
        out.push(c);
    }
    out
}

fn currency(locale: &str) -> Option<String> {
    let money = keywords(locale, "LC_MONETARY");
    let symbol = money.get("currency_symbol")?;
    let amount = group("1234567", money.get("mon_thousands_sep")?);
    let space = if money.get("p_sep_by_space").is_some_and(|v| v == "1") { " " } else { "" };
    Some(if money.get("p_cs_precedes").is_some_and(|v| v == "1") {
        format!("{symbol}{space}{amount}")
    } else {
        format!("{amount}{space}{symbol}")
    })
}

/// Rows of (label, value) for the preview card.
pub fn preview(locale: &str, prefs: Prefs) -> Vec<(&'static str, String)> {
    let clock = prefs.clock.unwrap_or_else(|| datetime_config::locale_clock(locale));
    let first_day = prefs.first_day.unwrap_or_else(|| datetime_config::locale_first_day(locale));
    const DAYS: [&str; 7] =
        ["Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"];
    let date_order = keywords(locale, "LC_TIME").remove("d_fmt").unwrap_or_default();
    // Follow the locale's numeric date order for the written-out date.
    let long = if date_order.starts_with("%m") {
        "+%A, %B %-d, %Y"
    } else if date_order.starts_with("%Y") {
        "+%Y %B %-d, %A"
    } else {
        "+%A, %-d %B %Y"
    };
    let time = match clock {
        ClockFormat::Hour24 => "+%H:%M",
        ClockFormat::Hour12 => "+%I:%M %p",
    };
    [
        ("Long Date", run(locale, "date", &[long])),
        ("Short Date", run(locale, "date", &["+%x"])),
        ("Time", run(locale, "date", &[time])),
        ("Number", run(locale, "/usr/bin/printf", &["%'.2f", "1234.56"])),
        ("Currency", currency(locale)),
        ("First Day of Week", DAYS.get(usize::from(first_day)).map(|d| d.to_string())),
    ]
    .into_iter()
    .map(|(name, value)| (name, value.unwrap_or_else(|| "Unavailable".to_owned())))
    .collect()
}

#[cfg(test)]
mod tests {
    #[test]
    fn groups_thousands() {
        assert_eq!(super::group("1234567", "."), "1.234.567");
        assert_eq!(super::group("123", ","), "123");
    }
}
