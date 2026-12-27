/// One launchable XFCE settings application.
#[derive(Clone, Debug)]
pub struct SettingsApp {
    pub name: String,
    pub description: String,
    /// Themed icon name or absolute file path.
    pub icon: String,
    /// Executable as written in `Exec=` (a name or an absolute path).
    pub program: String,
    pub args: Vec<String>,
    pub keywords: Vec<String>,
}

impl SettingsApp {
    /// True when every word of `query` occurs in the name, description or keywords.
    pub fn matches(&self, query: &str) -> bool {
        let text = format!(
            "{}\n{}\n{}",
            self.name,
            self.description,
            self.keywords.join("\n")
        )
        .to_lowercase();
        query
            .to_lowercase()
            .split_whitespace()
            .all(|word| text.contains(word))
    }
}
