use std::{
    fs::File,
    io::Read,
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
};

#[derive(Default)]
pub struct TitleArt {
    attempted: Option<PathBuf>,
    process: Option<Child>,
}

pub enum Image {
    Pending,
    Ready(Vec<u8>),
    Unavailable,
}

impl TitleArt {
    pub fn image(&mut self, root: &Path, local: &Path, romfs: &Path, tools_ready: bool) -> Image {
        if let Some(child) = self.process.as_mut() {
            if matches!(child.try_wait(), Ok(None)) {
                return Image::Pending;
            }
            self.process = None;
        }
        if !romfs
            .join("UI/cmn/menu_title/TitleBGDemo_00^u.szs")
            .is_file()
        {
            return Image::Unavailable;
        }
        let cache = local.join("launcher-title-art-v1");
        if let Ok(file) = File::open(cache.join("banner.png")) {
            let mut bytes = Vec::new();
            if file.take(12 * 1024 * 1024).read_to_end(&mut bytes).is_ok()
                && bytes.starts_with(b"\x89PNG\r\n\x1a\n")
                && bytes.ends_with(b"IEND\xaeB`\x82")
            {
                return Image::Ready(bytes);
            }
        }
        if !tools_ready || self.attempted.as_deref() == Some(romfs) {
            return Image::Unavailable;
        }
        let mut command = Command::new(crate::setup::local_python(root));
        command
            .arg(root.join("scripts/title-art.py"))
            .arg(romfs)
            .arg(&cache)
            .stdin(Stdio::null())
            .stdout(Stdio::null())
            .stderr(Stdio::null());
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            command.creation_flags(0x08000000);
        }
        self.process = command.spawn().ok();
        if self.process.is_some() {
            self.attempted = Some(romfs.to_path_buf());
            Image::Pending
        } else {
            Image::Unavailable
        }
    }
}
