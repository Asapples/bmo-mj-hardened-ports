//! Import extracted MK8 Deluxe account saves while the caller holds the game/data locks.
use mk8_manifest::{load, save, Result};
use serde::Deserialize;
use std::{
    fs,
    io::{self, Read, Write},
    path::{Path, PathBuf},
    time::{SystemTime, UNIX_EPOCH},
};

const USERDATA_BYTES: usize = 80_736;
// The 4.0.1 NACP allocates about 97 MiB for account data.
const SAVE_LIMIT: u64 = 128 << 20;

#[derive(Clone, Copy, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Target {
    Regular,
    Ctgp,
}

impl Target {
    fn name(self) -> &'static str {
        match self {
            Self::Regular => "regular",
            Self::Ctgp => "ctgp",
        }
    }

    pub(crate) fn folder(self, saves: &Path) -> PathBuf {
        saves.join(match self {
            Self::Regular => "save",
            Self::Ctgp => "save-ctgp",
        })
    }

    fn pending(self, backups: &Path) -> PathBuf {
        backups.join(format!(".pending-{}", self.name()))
    }

    fn backup(self, backups: &Path, [seconds, nonce]: [u64; 2]) -> PathBuf {
        backups.join(format!("{}-{seconds}-{nonce:016x}", self.name()))
    }
}

fn io_error(error: io::Error) -> String {
    format!("Não foi possível acessar os saves: {error}")
}

fn metadata(path: &Path) -> Result<Option<fs::Metadata>> {
    match fs::symlink_metadata(path) {
        Ok(meta) => {
            #[cfg(windows)]
            let linked = {
                use std::os::windows::fs::MetadataExt;
                meta.file_attributes() & 0x400 != 0
            };
            #[cfg(not(windows))]
            let linked = meta.file_type().is_symlink();
            if linked {
                return Err("Importação de save: caminho com link recusado.".into());
            }
            Ok(Some(meta))
        }
        Err(error) if error.kind() == io::ErrorKind::NotFound => Ok(None),
        Err(error) => Err(io_error(error)),
    }
}

fn directory(path: &Path) -> Result<bool> {
    match metadata(path)? {
        Some(meta) if meta.is_dir() => Ok(true),
        Some(_) => Err("Importação de save: o destino deve ser uma pasta.".into()),
        None => Ok(false),
    }
}

fn read_file(path: &Path, limit: u64) -> Result<Vec<u8>> {
    let meta = metadata(path)?.ok_or("A pasta selecionada não contém userdata.dat.")?;
    if !meta.is_file() {
        return Err("Importação de save: arquivo inválido.".into());
    }
    let mut bytes = Vec::new();
    fs::File::open(path)
        .and_then(|file| file.take(limit + 1).read_to_end(&mut bytes))
        .map_err(io_error)?;
    Ok(bytes)
}

fn validate_userdata(bytes: &[u8]) -> Result<()> {
    if bytes.len() != USERDATA_BYTES || !bytes.starts_with(b"SUTC") {
        return Err("Este userdata.dat não tem o formato de Mario Kart 8 Deluxe 4.0.1.".into());
    }
    let mut crc = crc32fast::Hasher::new();
    crc.update(&bytes[..0x38]);
    crc.update(&[0; 4]);
    crc.update(&bytes[0x3c..]);
    let actual = crc.finalize() ^ 0xb33778cd;
    let expected = u32::from_le_bytes(bytes[0x38..0x3c].try_into().unwrap());
    if actual != expected {
        return Err("O checksum de userdata.dat é inválido.".into());
    }
    Ok(())
}

fn write_file(path: &Path, bytes: &[u8]) -> Result<()> {
    let mut output = fs::File::create_new(path).map_err(io_error)?;
    output.write_all(bytes).map_err(io_error)?;
    output.sync_all().map_err(io_error)
}

fn optional_header(name: &str) -> Option<&'static [u8; 4]> {
    if name == "ghostlist.dat" {
        return Some(b"LGTC");
    }
    let stem = name.strip_suffix(".dat")?;
    if stem.len() <= 2 || !stem.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'_') {
        return None;
    }
    match &stem[..2] {
        "sg" | "fg" | "dg" => Some(b"0GTC"),
        "rp" => Some(b"0RTC"),
        _ => None,
    }
}

fn stage(source: &Path, account: &Path, userdata: &[u8]) -> Result<()> {
    fs::create_dir_all(account).map_err(io_error)?;
    write_file(&account.join("userdata.dat"), userdata)?;
    let mut remaining = SAVE_LIMIT - userdata.len() as u64;
    for entry in fs::read_dir(source).map_err(io_error)? {
        let entry = entry.map_err(io_error)?;
        let filename = entry.file_name();
        let Some(name) = filename.to_str() else {
            continue;
        };
        let Some(header) = optional_header(name) else {
            continue;
        };
        let data = read_file(&entry.path(), remaining)?;
        remaining = remaining
            .checked_sub(data.len() as u64)
            .ok_or("A pasta de save excede o limite da importação.")?;
        if !data.starts_with(header) || (name == "ghostlist.dat" && data.len() != 20_680) {
            return Err(format!("Arquivo de save inválido: {name}."));
        }
        write_file(&account.join(filename), &data)?;
    }
    Ok(())
}

pub fn recover(local: &Path, target: Target) -> Result<()> {
    let backups = local.join("save-backups");
    let pending = target.pending(&backups);
    if !directory(&backups)? || !directory(&pending)? {
        return Ok(());
    }
    let journal = pending.join("backup.json");
    if let Some(meta) = metadata(&journal)? {
        if !meta.is_file() || meta.len() > 128 {
            return Err("Registro de importação de save inválido.".into());
        }
        let id: [u64; 2] = load(&journal)?;
        let backup = target.backup(&backups, id);
        let saves = local.join("user-no-mii");
        let folder = target.folder(&saves);
        let account = folder.join("save_0");
        directory(&saves)?;
        directory(&folder)?;
        if directory(&backup)? && !directory(&account)? {
            fs::rename(backup, account).map_err(io_error)?;
        }
    }
    // Pending contains only staged copies and the journal. The previous save is outside it.
    fs::remove_dir_all(pending).map_err(io_error)
}

pub fn import(local: &Path, source: &Path, target: Target) -> Result<Option<PathBuf>> {
    if !source.is_absolute() || !directory(source)? {
        return Err("Selecione a pasta extraída que contém userdata.dat.".into());
    }
    let source = fs::canonicalize(source).map_err(io_error)?;
    let saves = local.join("user-no-mii");
    let folder = target.folder(&saves);
    let account = folder.join("save_0");
    let backups = local.join("save-backups");
    let pending = target.pending(&backups);
    if [account.as_path(), pending.as_path()]
        .iter()
        .any(|path| fs::canonicalize(path).is_ok_and(|path| source.starts_with(path)))
    {
        return Err("Selecione uma pasta de save fora do destino da importação.".into());
    }
    recover(local, target)?;
    let userdata = read_file(&source.join("userdata.dat"), USERDATA_BYTES as u64)?;
    validate_userdata(&userdata)?;
    directory(&saves)?;
    let folder_exists = directory(&folder)?;
    let replace = directory(&account)?;

    fs::create_dir_all(&backups).map_err(io_error)?;
    fs::create_dir(&pending).map_err(io_error)?;
    let result = (|| {
        let incoming = pending.join("incoming");
        let staged = incoming.join("save_0");
        stage(&source, &staged, &userdata)?;
        let backup = if replace {
            let seconds = SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .unwrap_or_default()
                .as_secs();
            let id = [seconds, rand::random()];
            let backup = target.backup(&backups, id);
            if metadata(&backup)?.is_some() {
                return Err("Já existe um backup com o mesmo nome. Tente novamente.".into());
            }
            let journal = pending.join("backup.json");
            save(&journal, &id)?;
            fs::OpenOptions::new()
                .write(true)
                .open(journal)
                .and_then(|file| file.sync_all())
                .map_err(io_error)?;
            fs::rename(&account, &backup).map_err(io_error)?;
            Some(backup)
        } else {
            None
        };
        if folder_exists {
            fs::rename(staged, account).map_err(io_error)?;
        } else {
            fs::create_dir_all(&saves).map_err(io_error)?;
            // Publish a new CTGP folder as a unit so an interrupted import can't suppress seeding.
            fs::rename(incoming, folder).map_err(io_error)?;
        }
        Ok(backup)
    })();
    match (result, recover(local, target)) {
        (Ok(backup), _) => Ok(backup),
        (Err(error), Ok(())) => Err(error),
        (Err(error), Err(recovery)) => {
            Err(format!("{error} Falha ao recuperar o save: {recovery}"))
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fixture() -> (PathBuf, PathBuf, Vec<u8>) {
        let root = std::env::temp_dir().join(format!("mk8-save-{:016x}", rand::random::<u64>()));
        let source = root.join("export");
        fs::create_dir_all(&source).unwrap();
        let mut data = vec![0; USERDATA_BYTES];
        data[..4].copy_from_slice(b"SUTC");
        data[0x195c] = 37;
        let checksum = crc32fast::hash(&data) ^ 0xb33778cd;
        data[0x38..0x3c].copy_from_slice(&checksum.to_le_bytes());
        fs::write(source.join("userdata.dat"), &data).unwrap();
        (root, source, data)
    }

    #[test]
    fn imports_a_new_ctgp_save_and_backs_up_a_whole_existing_account() {
        let (root, source, data) = fixture();
        let local = root.join("local");
        let saves = local.join("user-no-mii");
        let regular = Target::Regular.folder(&saves).join("save_0");
        let ctgp = Target::Ctgp.folder(&saves).join("save_0");
        fs::create_dir_all(&regular).unwrap();
        fs::write(regular.join("userdata.dat"), b"old progress").unwrap();
        fs::write(regular.join("rpold.dat"), b"old replay").unwrap();
        fs::write(source.join("rpnew.dat"), b"0RTCnew replay").unwrap();
        fs::write(source.join("unrelated.dat"), b"other emulator metadata").unwrap();

        assert!(import(&local, &source, Target::Ctgp).unwrap().is_none());
        assert_eq!(fs::read(ctgp.join("userdata.dat")).unwrap(), data);
        assert!(!ctgp.join("unrelated.dat").exists());
        assert_eq!(
            fs::read(regular.join("userdata.dat")).unwrap(),
            b"old progress"
        );
        let backup = import(&local, &source, Target::Regular).unwrap().unwrap();
        assert_eq!(
            fs::read(backup.join("userdata.dat")).unwrap(),
            b"old progress"
        );
        assert_eq!(fs::read(backup.join("rpold.dat")).unwrap(), b"old replay");
        assert_eq!(
            fs::read(regular.join("rpnew.dat")).unwrap(),
            b"0RTCnew replay"
        );
        assert!(!regular.join("rpold.dat").exists());
        assert!(import(&local, &regular, Target::Regular).is_err());
        assert_eq!(fs::read(source.join("userdata.dat")).unwrap(), data);
        fs::remove_dir_all(root).unwrap();
    }

    #[test]
    fn rejects_bad_inputs_before_replacing_the_account() {
        let (root, source, mut data) = fixture();
        let local = root.join("local");
        let regular = Target::Regular
            .folder(&local.join("user-no-mii"))
            .join("save_0");
        fs::create_dir_all(&regular).unwrap();
        fs::write(regular.join("userdata.dat"), b"already here").unwrap();
        assert!(validate_userdata(&data[..79_472]).is_err());
        data[0x38] ^= 1;
        fs::write(source.join("userdata.dat"), &data).unwrap();
        assert!(import(&local, &source, Target::Regular)
            .unwrap_err()
            .contains("checksum"));
        data[0x38] ^= 1;
        fs::write(source.join("userdata.dat"), &data).unwrap();
        fs::write(source.join("ghostlist.dat"), b"bad index").unwrap();
        assert!(import(&local, &source, Target::Regular).is_err());
        assert_eq!(
            fs::read(regular.join("userdata.dat")).unwrap(),
            b"already here"
        );
        assert_eq!(fs::read_dir(local.join("save-backups")).unwrap().count(), 0);
        fs::remove_dir_all(root).unwrap();
    }

    #[test]
    fn interrupted_replacement_restores_missing_account_and_keeps_completed_backup() {
        let (root, _, data) = fixture();
        let local = root.join("local");
        let target = Target::Regular;
        let account = target.folder(&local.join("user-no-mii")).join("save_0");
        let backups = local.join("save-backups");
        let pending = target.pending(&backups);
        let id = [42, 17];
        let backup = target.backup(&backups, id);
        fs::create_dir_all(account.parent().unwrap()).unwrap();
        fs::create_dir_all(&backup).unwrap();
        fs::write(backup.join("userdata.dat"), b"recover me").unwrap();
        save(&pending.join("backup.json"), &id).unwrap();
        stage(
            &root.join("export"),
            &pending.join("incoming/save_0"),
            &data,
        )
        .unwrap();
        recover(&local, target).unwrap();
        assert_eq!(
            fs::read(account.join("userdata.dat")).unwrap(),
            b"recover me"
        );
        assert!(!pending.exists());
        fs::rename(&account, &backup).unwrap();
        save(&pending.join("backup.json"), &id).unwrap();
        fs::create_dir_all(&account).unwrap();
        fs::write(account.join("userdata.dat"), &data).unwrap();
        recover(&local, target).unwrap();
        assert_eq!(fs::read(account.join("userdata.dat")).unwrap(), data);
        assert_eq!(
            fs::read(backup.join("userdata.dat")).unwrap(),
            b"recover me"
        );
        fs::remove_dir_all(root).unwrap();
    }
}
