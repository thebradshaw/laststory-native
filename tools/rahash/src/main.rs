//! rahash DISC: prints the RetroAchievements hash of a Wii disc image, as rcheevos makes it
//! (src/hash/rc_hash_disc.c, rc_hash_wii), from the raw disc that nod reads out of any format:
//! ISO, WBFS, RVZ, WIA, CISO. The launcher keeps it, and the game names its disc to
//! RetroAchievements by it. It says nothing else on stdout; problems go to stderr, exit code 1.
use std::io::{Read, Seek, SeekFrom};

use md5::{Digest, Md5};

const MAIN_HEADER_SIZE: usize = 0x80;
const REGION_CODE_ADDRESS: u64 = 0x4E000;
const CLUSTER_SIZE: usize = 0x7C00;
const MAX_CLUSTER_COUNT: u64 = 1024;

fn be32(b: &[u8]) -> u32 { u32::from_be_bytes([b[0], b[1], b[2], b[3]]) }

struct Disc<R: Read + Seek>(R);
impl<R: Read + Seek> Disc<R> {
    // Like rcheevos' reads: what can't be read is left as zeros.
    fn at(&mut self, offset: u64, buf: &mut [u8]) {
        buf.fill(0);
        if self.0.seek(SeekFrom::Start(offset)).is_err() { return; }
        let mut got = 0;
        while got < buf.len() {
            match self.0.read(&mut buf[got..]) { Ok(0) | Err(_) => break, Ok(n) => got += n }
        }
    }
    fn u32(&mut self, offset: u64) -> u32 { let mut q = [0u8; 4]; self.at(offset, &mut q); be32(&q) }
}

fn hash<R: Read + Seek>(d: &mut Disc<R>) -> Result<String, String> {
    let mut md5 = Md5::new();
    let mut q = [0u8; 1];
    d.at(0x61, &mut q);
    let encrypted = q[0] == 0;
    let mut header = [0u8; MAIN_HEADER_SIZE];
    d.at(0, &mut header);
    md5.update(header);
    let mut region = [0u8; 4];
    d.at(REGION_CODE_ADDRESS, &mut region);
    md5.update(region);

    let mut info = [0u32; 8];
    for (i, v) in info.iter_mut().enumerate() { *v = d.u32(0x40000 + 4 * i as u64); }
    let total: u32 = (0..4).map(|i| info[2 * i]).sum();
    if total == 0 { return Err("No partitions found".into()); }
    if total > 16 { return Err("Too many partitions".into()); }
    let mut table = Vec::new();                      // (offset >> 2, kind)
    for i in 0..4 {
        for j in 0..info[2 * i] as u64 {
            let at = ((info[2 * i + 1] as u64) << 2) + 8 * j;
            table.push((d.u32(at), d.u32(at + 4)));
        }
    }
    let mut buf = vec![0u8; CLUSTER_SIZE];
    for (offset, kind) in table {
        if kind == 1 { continue; }                   // not the update partition
        let part = (offset as u64) << 2;
        let tmd_size = (d.u32(part + 0x2A4) as usize).min(CLUSTER_SIZE);
        let tmd_offset = (d.u32(part + 0x2A8) as u64) << 2;
        d.at(part + tmd_offset, &mut buf[..tmd_size]);
        md5.update(&buf[..tmd_size]);
        // (as rcheevos does it: the partition's data offset is taken from the disc's start, not the partition's)
        let part_offset = (d.u32(part + 0x2B8) as u64) << 2;
        let part_size = (d.u32(part + 0x2BC) as u64) << 2;
        if !encrypted { return Err("Decrypted Wii discs are not handled".into()); }
        let clusters = (part_size / 0x8000).min(MAX_CLUSTER_COUNT);
        for ix in 0..clusters {
            d.at(part_offset + ix * 0x8000 + 0x400, &mut buf);
            md5.update(&buf);
        }
    }
    Ok(md5.finalize().iter().map(|b| format!("{b:02x}")).collect())
}

fn main() {
    let Some(path) = std::env::args().nth(1) else { eprintln!("rahash DISC"); std::process::exit(2) };
    let reader = match nod::read::DiscReader::new(&path, &nod::read::DiscOptions::default()) {
        Ok(r) => r,
        Err(e) => { eprintln!("{path}: {e}"); std::process::exit(1) }
    };
    match hash(&mut Disc(reader)) {
        Ok(h) => println!("{h}"),
        Err(e) => { eprintln!("{path}: {e}"); std::process::exit(1) }
    }
}
