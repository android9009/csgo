use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub(crate) struct StateData {
    pub username: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub type7_blob: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub type7_updated_at: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub last_loaded_config_id: Option<i32>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub last_loaded_style_id: Option<i32>,
    pub next_entry_id: i32,
    pub log: Vec<LogEntryData>,
    pub serial: String,
    pub created_at: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LogEntryData {
    pub entry_id: i32,
    pub timestamp: i32,
    pub entry_type: String,
    pub author: String,
    pub name: String,
    pub created_at: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub deleted_at: Option<i32>,
}

pub struct UserData {
    pub username: String,
    pub type7_blob: Option<String>,
    pub type7_updated_at: Option<String>,
    pub last_loaded_config_id: Option<i32>,
    pub last_loaded_style_id: Option<i32>,
    pub serial: String,
    pub created_at: String,
}

#[derive(Debug, Clone, Serialize)]
pub struct ScriptRow {
    pub entry_id: i32,
    pub name: String,
    pub content: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct BrandingSettings {
    pub menu_title: String,
    pub about_title: String,
    pub watermark_logo: String,
    pub about_branch: String,
    pub about_updated: String,
    pub about_valid_until: String,
    pub profile_till_label: String,
    pub profile_till_value: String,
    pub hide_chat: bool,
    pub menu_width: f32,
    pub menu_height: f32,
    pub customizer_width: f32,
    pub customizer_height: f32,
    pub hidden_tabs: Vec<String>,
    pub tab_order: Vec<String>,
}

impl Default for BrandingSettings {
    fn default() -> Self {
        Self {
            menu_title: "FEMBOYLOSE".to_string(),
            about_title: "FEMBOYLOSE".to_string(),
            watermark_logo: "femboylose".to_string(),
            about_branch: "v2.0.0".to_string(),
            about_updated: "22.11.2026".to_string(),
            about_valid_until: "Lifetime".to_string(),
            profile_till_label: "Valid until".to_string(),
            profile_till_value: "Lifetime".to_string(),
            hide_chat: false,
            menu_width: 0.0,
            menu_height: 0.0,
            customizer_width: 320.0,
            customizer_height: 330.0,
            hidden_tabs: Vec::new(),
            tab_order: Vec::new(),
        }
    }
}
