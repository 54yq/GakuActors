use serde_json::{json, Value};
use std::{
    cmp::Ordering,
    ffi::c_void,
    fs,
    path::{Path, PathBuf},
    time::{SystemTime, UNIX_EPOCH},
};

pub const CACHE_TTL_SECS: u64 = 6 * 3600;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RepoConfig {
    pub owner: String,
    pub repo: String,
    pub current_version: String,
}

impl RepoConfig {
    pub fn new(owner: impl Into<String>, repo: impl Into<String>, current_version: impl Into<String>) -> Self {
        Self {
            owner: owner.into(),
            repo: repo.into(),
            current_version: current_version.into(),
        }
    }

    pub fn gaku_actors() -> Self {
        Self::new("54yq", "GakuActors", env!("CARGO_PKG_VERSION"))
    }

    pub fn latest_release_path(&self) -> String {
        format!("/repos/{}/{}/releases/latest", self.owner, self.repo)
    }

    pub fn releases_list_path(&self) -> String {
        format!("/repos/{}/{}/releases?per_page=1", self.owner, self.repo)
    }

    pub fn repository_url(&self) -> String {
        format!("https://github.com/{}/{}", self.owner, self.repo)
    }

    pub fn releases_page_url(&self) -> String {
        format!("{}/releases", self.repository_url())
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ReleaseInfo {
    pub tag_name: String,
    pub html_url: String,
    pub prerelease: bool,
    pub summary: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum VersionOutcome {
    UpToDate {
        latest_tag: String,
        html_url: String,
        from_cache: bool,
    },
    UpdateAvailable {
        latest_tag: String,
        html_url: String,
        prerelease: bool,
        summary: String,
        from_cache: bool,
    },
    AheadOfRelease {
        latest_tag: String,
        html_url: String,
        from_cache: bool,
    },
    Failed {
        reason: String,
    },
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SemVer {
    pub major: u64,
    pub minor: u64,
    pub patch: u64,
    pub pre: Vec<PreIdent>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum PreIdent {
    Num(u64),
    Alpha(String),
}

impl Ord for PreIdent {
    fn cmp(&self, other: &Self) -> Ordering {
        match (self, other) {
            (PreIdent::Num(a), PreIdent::Num(b)) => a.cmp(b),
            (PreIdent::Num(_), PreIdent::Alpha(_)) => Ordering::Less,
            (PreIdent::Alpha(_), PreIdent::Num(_)) => Ordering::Greater,
            (PreIdent::Alpha(a), PreIdent::Alpha(b)) => a.cmp(b),
        }
    }
}

impl PartialOrd for PreIdent {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

impl Ord for SemVer {
    fn cmp(&self, other: &Self) -> Ordering {
        (self.major, self.minor, self.patch)
            .cmp(&(other.major, other.minor, other.patch))
            .then_with(|| match (self.pre.is_empty(), other.pre.is_empty()) {
                (true, true) => Ordering::Equal,
                (true, false) => Ordering::Greater,
                (false, true) => Ordering::Less,
                (false, false) => {
                    for (a, b) in self.pre.iter().zip(other.pre.iter()) {
                        let ord = a.cmp(b);
                        if ord != Ordering::Equal {
                            return ord;
                        }
                    }
                    self.pre.len().cmp(&other.pre.len())
                }
            })
    }
}

impl PartialOrd for SemVer {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

pub fn parse_semver(raw: &str) -> Option<SemVer> {
    let trimmed = raw.trim().trim_start_matches(['v', 'V']);
    if trimmed.is_empty() {
        return None;
    }
    let without_build = trimmed.split('+').next().unwrap_or(trimmed);
    let mut parts = without_build.splitn(2, '-');
    let core = parts.next()?;
    let pre_str = parts.next();

    let mut nums = core.split('.');
    let major = nums.next()?.parse::<u64>().ok()?;
    let minor = nums.next().unwrap_or("0").parse::<u64>().ok()?;
    let patch = nums.next().unwrap_or("0").parse::<u64>().ok()?;
    if nums.next().is_some() {
        return None;
    }

    let mut pre = Vec::new();
    if let Some(p) = pre_str {
        if p.is_empty() {
            return None;
        }
        for ident in p.split('.') {
            if ident.is_empty() {
                return None;
            }
            if let Ok(n) = ident.parse::<u64>() {
                pre.push(PreIdent::Num(n));
            } else {
                pre.push(PreIdent::Alpha(ident.to_ascii_lowercase()));
            }
        }
    }

    Some(SemVer {
        major,
        minor,
        patch,
        pre,
    })
}

pub fn compare_release(current: &str, release: &ReleaseInfo, from_cache: bool) -> VersionOutcome {
    let Some(cur) = parse_semver(current) else {
        return VersionOutcome::Failed {
            reason: format!("本地版本号格式无法解析：{current}"),
        };
    };
    let Some(remote) = parse_semver(&release.tag_name) else {
        return VersionOutcome::Failed {
            reason: format!("远端版本号格式无法解析：{}", release.tag_name),
        };
    };

    match remote.cmp(&cur) {
        Ordering::Greater => VersionOutcome::UpdateAvailable {
            latest_tag: release.tag_name.clone(),
            html_url: release.html_url.clone(),
            prerelease: release.prerelease,
            summary: release.summary.clone(),
            from_cache,
        },
        Ordering::Equal => VersionOutcome::UpToDate {
            latest_tag: release.tag_name.clone(),
            html_url: release.html_url.clone(),
            from_cache,
        },
        Ordering::Less => VersionOutcome::AheadOfRelease {
            latest_tag: release.tag_name.clone(),
            html_url: release.html_url.clone(),
            from_cache,
        },
    }
}

pub fn parse_release_object(value: &Value) -> Option<ReleaseInfo> {
    let tag_name = value.get("tag_name")?.as_str()?.trim().to_owned();
    let html_url = value.get("html_url")?.as_str()?.trim().to_owned();
    if tag_name.is_empty() || !is_safe_github_url(&html_url) {
        return None;
    }
    let prerelease = value
        .get("prerelease")
        .and_then(Value::as_bool)
        .unwrap_or(false);
    let summary = value
        .get("name")
        .and_then(Value::as_str)
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .or_else(|| {
            value
                .get("body")
                .and_then(Value::as_str)
                .and_then(|b| b.lines().map(str::trim).find(|l| !l.is_empty()))
        })
        .unwrap_or("")
        .chars()
        .take(120)
        .collect();

    Some(ReleaseInfo {
        tag_name,
        html_url,
        prerelease,
        summary,
    })
}

pub fn parse_release_payload(body: &str) -> Option<ReleaseInfo> {
    let value: Value = serde_json::from_str(body).ok()?;
    if let Some(arr) = value.as_array() {
        arr.iter().find_map(parse_release_object)
    } else {
        parse_release_object(&value)
    }
}

pub fn is_safe_github_url(url: &str) -> bool {
    let trimmed = url.trim();
    trimmed.starts_with("https://github.com/")
        && !trimmed.chars().any(|c| c.is_control() || c.is_whitespace())
}

pub fn default_cache_path(config: &RepoConfig) -> Option<PathBuf> {
    let base = std::env::var_os("LOCALAPPDATA")?;
    let safe_repo: String = config
        .repo
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() || c == '-' || c == '_' { c } else { '_' })
        .collect();
    Some(
        PathBuf::from(base)
            .join(&safe_repo)
            .join("version_check_cache.json"),
    )
}

fn now_unix_secs() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs()
}

pub fn read_valid_cache(path: &Path, config: &RepoConfig, now_secs: u64, ttl_secs: u64) -> Option<ReleaseInfo> {
    let raw = fs::read_to_string(path).ok()?;
    let v: Value = serde_json::from_str(&raw).ok()?;
    if v.get("owner")?.as_str()? != config.owner || v.get("repo")?.as_str()? != config.repo {
        return None;
    }
    let checked_at = v.get("checked_at")?.as_u64()?;
    if now_secs.saturating_sub(checked_at) > ttl_secs {
        return None;
    }
    parse_release_object(v.get("release")?)
}

pub fn write_cache(path: &Path, config: &RepoConfig, release: &ReleaseInfo, now_secs: u64) -> std::io::Result<()> {
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }
    let payload = json!({
        "owner": config.owner,
        "repo": config.repo,
        "checked_at": now_secs,
        "release": {
            "tag_name": release.tag_name,
            "html_url": release.html_url,
            "prerelease": release.prerelease,
            "name": release.summary,
        }
    });
    fs::write(path, serde_json::to_string_pretty(&payload).unwrap_or_default())
}

pub fn check_github_release(config: &RepoConfig, force_refresh: bool) -> VersionOutcome {
    let cache_path = default_cache_path(config);
    let now = now_unix_secs();

    if !force_refresh {
        if let Some(path) = cache_path.as_deref() {
            if let Some(cached) = read_valid_cache(path, config, now, CACHE_TTL_SECS) {
                return compare_release(&config.current_version, &cached, true);
            }
        }
    }

    let user_agent = format!("{}/{}", config.repo, config.current_version);
    let latest = match winhttp_get("api.github.com", &config.latest_release_path(), &user_agent) {
        Ok((200, body)) => Ok(body),
        Ok((404, _)) => match winhttp_get("api.github.com", &config.releases_list_path(), &user_agent) {
            Ok((200, body)) => Ok(body),
            Ok((403, _)) => Err("GitHub API 请求受限（可能触发频率限制），请稍后再试。".into()),
            Ok((code, _)) => Err(format!("GitHub 返回状态码 {code}，未能获取发布信息。")),
            Err(e) => Err(e),
        },
        Ok((403, _)) => Err("GitHub API 请求受限（可能触发频率限制），请稍后再试。".into()),
        Ok((code, _)) => Err(format!("GitHub 返回状态码 {code}，未能获取发布信息。")),
        Err(e) => Err(e),
    };

    let body = match latest {
        Ok(b) => b,
        Err(reason) => return VersionOutcome::Failed { reason },
    };

    let Some(release) = parse_release_payload(&body) else {
        return VersionOutcome::Failed {
            reason: "未在 GitHub 仓库找到可用的 Release。".into(),
        };
    };

    if let Some(path) = cache_path.as_deref() {
        let _ = write_cache(path, config, &release, now);
    }

    compare_release(&config.current_version, &release, false)
}

pub fn open_github_url(url: &str) -> Result<(), String> {
    if !is_safe_github_url(url) {
        return Err("无效的 GitHub 链接。".into());
    }
    #[cfg(windows)]
    {
        #[link(name = "shell32")]
        extern "system" {
            fn ShellExecuteW(
                hwnd: *mut c_void,
                operation: *const u16,
                file: *const u16,
                parameters: *const u16,
                directory: *const u16,
                show_cmd: i32,
            ) -> isize;
        }
        let op = wide("open");
        let target = wide(url.trim());
        let rc = unsafe {
            ShellExecuteW(
                std::ptr::null_mut(),
                op.as_ptr(),
                target.as_ptr(),
                std::ptr::null(),
                std::ptr::null(),
                1,
            )
        };
        if rc <= 32 {
            return Err("无法调用系统浏览器打开 GitHub 页面。".into());
        }
        Ok(())
    }
    #[cfg(not(windows))]
    {
        let _ = url;
        Err("当前平台暂不支持自动打开浏览器。".into())
    }
}

fn wide(s: &str) -> Vec<u16> {
    s.encode_utf16().chain(Some(0)).collect()
}

#[cfg(windows)]
fn winhttp_get(host: &str, path: &str, user_agent: &str) -> Result<(u32, String), String> {
    type HInternet = *mut c_void;
    const WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY: u32 = 4;
    const WINHTTP_ACCESS_TYPE_DEFAULT_PROXY: u32 = 0;
    const INTERNET_DEFAULT_HTTPS_PORT: u16 = 443;
    const WINHTTP_FLAG_SECURE: u32 = 0x0080_0000;
    const WINHTTP_QUERY_STATUS_CODE: u32 = 19;
    const WINHTTP_QUERY_FLAG_NUMBER: u32 = 0x2000_0000;
    const WINHTTP_ADDREQ_FLAG_ADD: u32 = 0x2000_0000;
    const MAX_RESPONSE_BYTES: usize = 512 * 1024;

    #[link(name = "winhttp")]
    extern "system" {
        fn WinHttpOpen(
            agent: *const u16,
            access_type: u32,
            proxy: *const u16,
            proxy_bypass: *const u16,
            flags: u32,
        ) -> HInternet;
        fn WinHttpSetTimeouts(
            internet: HInternet,
            resolve_timeout: i32,
            connect_timeout: i32,
            send_timeout: i32,
            receive_timeout: i32,
        ) -> i32;
        fn WinHttpConnect(
            session: HInternet,
            server_name: *const u16,
            server_port: u16,
            reserved: u32,
        ) -> HInternet;
        fn WinHttpOpenRequest(
            connect: HInternet,
            verb: *const u16,
            object_name: *const u16,
            version: *const u16,
            referrer: *const u16,
            accept_types: *const *const u16,
            flags: u32,
        ) -> HInternet;
        fn WinHttpAddRequestHeaders(
            request: HInternet,
            headers: *const u16,
            headers_length: u32,
            modifiers: u32,
        ) -> i32;
        fn WinHttpSendRequest(
            request: HInternet,
            headers: *const u16,
            headers_length: u32,
            optional: *mut c_void,
            optional_length: u32,
            total_length: u32,
            context: usize,
        ) -> i32;
        fn WinHttpReceiveResponse(request: HInternet, reserved: *mut c_void) -> i32;
        fn WinHttpQueryHeaders(
            request: HInternet,
            info_level: u32,
            name: *const u16,
            buffer: *mut c_void,
            buffer_length: *mut u32,
            index: *mut u32,
        ) -> i32;
        fn WinHttpQueryDataAvailable(request: HInternet, bytes_available: *mut u32) -> i32;
        fn WinHttpReadData(
            request: HInternet,
            buffer: *mut c_void,
            bytes_to_read: u32,
            bytes_read: *mut u32,
        ) -> i32;
        fn WinHttpCloseHandle(internet: HInternet) -> i32;
    }

    struct Handle(HInternet);
    impl Drop for Handle {
        fn drop(&mut self) {
            if !self.0.is_null() {
                unsafe {
                    WinHttpCloseHandle(self.0);
                }
            }
        }
    }

    let agent_w = wide(user_agent);
    let mut session = unsafe {
        WinHttpOpen(
            agent_w.as_ptr(),
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            std::ptr::null(),
            std::ptr::null(),
            0,
        )
    };
    if session.is_null() {
        session = unsafe {
            WinHttpOpen(
                agent_w.as_ptr(),
                WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                std::ptr::null(),
                std::ptr::null(),
                0,
            )
        };
    }
    if session.is_null() {
        return Err("无法初始化网络会话。".into());
    }
    let session = Handle(session);

    unsafe {
        WinHttpSetTimeouts(session.0, 5000, 6000, 6000, 8000);
    }

    let host_w = wide(host);
    let connect = unsafe { WinHttpConnect(session.0, host_w.as_ptr(), INTERNET_DEFAULT_HTTPS_PORT, 0) };
    if connect.is_null() {
        return Err("无法连接 GitHub 服务器。".into());
    }
    let connect = Handle(connect);

    let verb_w = wide("GET");
    let path_w = wide(path);
    let request = unsafe {
        WinHttpOpenRequest(
            connect.0,
            verb_w.as_ptr(),
            path_w.as_ptr(),
            std::ptr::null(),
            std::ptr::null(),
            std::ptr::null(),
            WINHTTP_FLAG_SECURE,
        )
    };
    if request.is_null() {
        return Err("无法创建 GitHub 请求。".into());
    }
    let request = Handle(request);

    let headers_w = wide("Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n");
    unsafe {
        WinHttpAddRequestHeaders(
            request.0,
            headers_w.as_ptr(),
            u32::MAX,
            WINHTTP_ADDREQ_FLAG_ADD,
        );
    }

    let sent = unsafe {
        WinHttpSendRequest(
            request.0,
            std::ptr::null(),
            0,
            std::ptr::null_mut(),
            0,
            0,
            0,
        )
    };
    if sent == 0 {
        return Err("无法访问 GitHub（请检查网络或代理设置）。".into());
    }

    if unsafe { WinHttpReceiveResponse(request.0, std::ptr::null_mut()) } == 0 {
        return Err("等待 GitHub 响应超时或连接中断。".into());
    }

    let mut status_code: u32 = 0;
    let mut status_len = std::mem::size_of::<u32>() as u32;
    let queried = unsafe {
        WinHttpQueryHeaders(
            request.0,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            std::ptr::null(),
            (&mut status_code as *mut u32).cast::<c_void>(),
            &mut status_len,
            std::ptr::null_mut(),
        )
    };
    if queried == 0 {
        return Err("无法读取 GitHub HTTP 状态码。".into());
    }

    let mut bytes = Vec::new();
    loop {
        let mut available: u32 = 0;
        if unsafe { WinHttpQueryDataAvailable(request.0, &mut available) } == 0 {
            return Err("读取 GitHub 响应失败。".into());
        }
        if available == 0 {
            break;
        }
        let to_read = (available as usize).min(16 * 1024);
        if bytes.len() + to_read > MAX_RESPONSE_BYTES {
            break;
        }
        let start = bytes.len();
        bytes.resize(start + to_read, 0);
        let mut read: u32 = 0;
        if unsafe {
            WinHttpReadData(
                request.0,
                bytes[start..].as_mut_ptr().cast::<c_void>(),
                to_read as u32,
                &mut read,
            )
        } == 0
        {
            return Err("读取 GitHub 响应数据中断。".into());
        }
        bytes.truncate(start + read as usize);
        if read == 0 {
            break;
        }
    }

    let body = String::from_utf8_lossy(&bytes).into_owned();
    Ok((status_code, body))
}

#[cfg(not(windows))]
fn winhttp_get(_host: &str, _path: &str, _user_agent: &str) -> Result<(u32, String), String> {
    Err("当前平台暂不支持 WinHTTP。".into())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn semver_compares_numeric_and_prerelease_correctly() {
        assert!(parse_semver("v0.5.0-test.1").unwrap() < parse_semver("0.5.0").unwrap());
        assert!(parse_semver("v0.5.0-test.1").unwrap() < parse_semver("v0.5.0-test.2").unwrap());
        assert!(parse_semver("0.5.9").unwrap() < parse_semver("0.5.10").unwrap());
        assert!(parse_semver("0.5.0-test.1").unwrap() < parse_semver("0.5.17").unwrap());
        assert_eq!(parse_semver("v0.5.17"), parse_semver("0.5.17"));
        assert!(parse_semver("not-a-version").is_none());
    }

    #[test]
    fn compares_release_states() {
        let rel = ReleaseInfo {
            tag_name: "v0.6.0".into(),
            html_url: "https://github.com/54yq/GakuActors/releases/tag/v0.6.0".into(),
            prerelease: false,
            summary: "Release 0.6.0".into(),
        };
        assert!(matches!(
            compare_release("0.5.17", &rel, false),
            VersionOutcome::UpdateAvailable { .. }
        ));
        assert!(matches!(
            compare_release("0.6.0", &rel, false),
            VersionOutcome::UpToDate { .. }
        ));
        assert!(matches!(
            compare_release("0.6.1", &rel, false),
            VersionOutcome::AheadOfRelease { .. }
        ));
    }

    #[test]
    fn parses_single_and_array_release_payloads() {
        let single = r#"{
            "tag_name": "v0.5.18",
            "html_url": "https://github.com/54yq/GakuActors/releases/tag/v0.5.18",
            "prerelease": false,
            "name": "GakuActors 0.5.18"
        }"#;
        let parsed = parse_release_payload(single).unwrap();
        assert_eq!(parsed.tag_name, "v0.5.18");
        assert!(!parsed.prerelease);

        let array = r#"[{
            "tag_name": "v0.5.0-test.1",
            "html_url": "https://github.com/54yq/GakuActors/releases/tag/v0.5.0-test.1",
            "prerelease": true,
            "body": "测试版说明\n第二行"
        }]"#;
        let parsed_arr = parse_release_payload(array).unwrap();
        assert_eq!(parsed_arr.tag_name, "v0.5.0-test.1");
        assert!(parsed_arr.prerelease);
        assert_eq!(parsed_arr.summary, "测试版说明");
    }

    #[test]
    fn validates_github_urls() {
        assert!(is_safe_github_url("https://github.com/54yq/GakuActors/releases/tag/v0.5.17"));
        assert!(!is_safe_github_url("http://github.com/54yq/GakuActors"));
        assert!(!is_safe_github_url("https://evil.example.com/54yq/GakuActors"));
        assert!(!is_safe_github_url("https://github.com/54yq/GakuActors\nmalicious"));
    }

    #[test]
    fn cache_roundtrip_and_expiry() {
        let dir = std::env::temp_dir().join(format!(
            "gakuactors_ver_test_{}",
            std::process::id()
        ));
        let path = dir.join("cache.json");
        let cfg = RepoConfig::new("54yq", "GakuActors", "0.5.17");
        let rel = ReleaseInfo {
            tag_name: "v0.5.18".into(),
            html_url: "https://github.com/54yq/GakuActors/releases/tag/v0.5.18".into(),
            prerelease: false,
            summary: "New".into(),
        };
        write_cache(&path, &cfg, &rel, 1000).unwrap();
        assert_eq!(
            read_valid_cache(&path, &cfg, 1000 + 60, CACHE_TTL_SECS),
            Some(rel.clone())
        );
        assert_eq!(
            read_valid_cache(&path, &cfg, 1000 + CACHE_TTL_SECS + 1, CACHE_TTL_SECS),
            None
        );
        let other_cfg = RepoConfig::new("54yq", "GakuStage", "0.1.0");
        assert_eq!(
            read_valid_cache(&path, &other_cfg, 1000 + 60, CACHE_TTL_SECS),
            None
        );
        let _ = fs::remove_dir_all(&dir);
    }
}
