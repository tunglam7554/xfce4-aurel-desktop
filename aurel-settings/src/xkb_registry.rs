//! Keyboard layouts and option names from the system's XKB rules list.

use std::collections::HashMap;

/// One XKB layout, optionally with a variant.
#[derive(Clone, PartialEq, Eq, Debug)]
pub struct Source {
    pub layout: String,
    pub variant: String,
}

impl Source {
    pub fn id(&self) -> String {
        if self.variant.is_empty() {
            self.layout.clone()
        } else {
            format!("{} ({})", self.layout, self.variant)
        }
    }
}

#[derive(Clone)]
pub struct Layout {
    pub source: Source,
    pub name: String,
    /// Language heading, taken from the name: "English (US)" is under "English".
    pub group: String,
    /// Country name, when the layout id is a country code.
    pub region: String,
}

impl Layout {
    pub fn subtitle(&self) -> String {
        if self.region.is_empty() {
            self.source.id()
        } else {
            format!("{} · {}", self.region, self.source.id())
        }
    }

    pub fn matches(&self, query: &str) -> bool {
        let text = format!(
            "{}\n{}\n{}\n{}",
            self.name, self.region, self.source.layout, self.source.variant
        )
        .to_lowercase();
        query.to_lowercase().split_whitespace().all(|word| text.contains(word))
    }
}

#[derive(Default)]
pub struct Registry {
    /// Sorted by group, then name.
    pub layouts: Vec<Layout>,
    options: HashMap<String, String>,
}

impl Registry {
    /// Reads the rules list. Missing files give an empty registry.
    pub fn load() -> Self {
        let read = |path: &str| std::fs::read_to_string(path).unwrap_or_default();
        let mut rules = read("/usr/share/X11/xkb/rules/evdev.lst");
        if rules.is_empty() {
            rules = read("/usr/share/X11/xkb/rules/base.lst");
        }
        parse(&rules, &read("/usr/share/zoneinfo/iso3166.tab"))
    }

    pub fn find(&self, source: &Source) -> Option<&Layout> {
        self.layouts.iter().find(|layout| &layout.source == source)
    }

    /// The layout's name, or its id when the metadata does not know it.
    pub fn name(&self, source: &Source) -> String {
        self.find(source).map_or_else(|| source.id(), |l| l.name.clone())
    }

    /// Human-readable name of an option such as `grp:alt_shift_toggle`.
    pub fn option_name<'a>(&'a self, option: &'a str) -> &'a str {
        self.options.get(option).map_or(option, String::as_str)
    }
}

fn parse(rules: &str, countries: &str) -> Registry {
    let countries: HashMap<String, &str> = countries
        .lines()
        .filter(|line| !line.starts_with('#'))
        .filter_map(|line| line.split_once('\t'))
        .map(|(code, name)| (code.to_lowercase(), name))
        .collect();
    let mut registry = Registry::default();
    let mut section = "";

    for line in rules.lines() {
        if let Some(name) = line.strip_prefix('!') {
            section = name.trim();
            continue;
        }
        let Some((key, value)) = line.trim().split_once(char::is_whitespace) else {
            continue;
        };
        let value = value.trim();
        let (layout, variant, name) = match section {
            "layout" if key != "custom" => (key, "", value),
            "variant" => match value.split_once(": ") {
                Some((layout, name)) => (layout, key, name),
                None => continue,
            },
            "option" => {
                registry.options.insert(key.to_owned(), value.to_owned());
                continue;
            }
            _ => continue,
        };
        let source = Source { layout: layout.to_owned(), variant: variant.to_owned() };
        if registry.find(&source).is_none() {
            registry.layouts.push(Layout {
                source,
                name: name.to_owned(),
                group: name.split(" (").next().unwrap_or(name).to_owned(),
                region: countries.get(layout).copied().unwrap_or_default().to_owned(),
            });
        }
    }
    registry
        .layouts
        .sort_by(|a, b| (&a.group, &a.name).cmp(&(&b.group, &b.name)));
    registry
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_layouts_variants_and_options() {
        let registry = parse(
            "! layout\n  us  English (US)\n  vn  Vietnamese\n! variant\n  intl  us: English (US, intl.)\n! option\n  grp:alt_shift_toggle  Alt+Shift\n",
            "# c\nVN\tVietnam\nUS\tUnited States\n",
        );
        assert_eq!(registry.layouts.len(), 3);
        let intl = Source { layout: "us".into(), variant: "intl".into() };
        assert_eq!(registry.find(&intl).unwrap().group, "English");
        assert!(registry.find(&intl).unwrap().matches("united intl"));
        assert_eq!(registry.option_name("grp:alt_shift_toggle"), "Alt+Shift");
    }
}
