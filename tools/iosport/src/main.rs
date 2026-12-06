//! iosport — Unified debug CLI for OnePlus 12 iOS port
//!
//! Wraps op10tool (native boot) and oneios-tool (hosted boot) behind one command.
//!
//! Usage:
//!   iosport boot-log      # Capture and decode boot log (USB UDP 5140 or adb)
//!   iosport panic         # Fetch and symbolize last panic
//!   iosport log --follow  # Live console (UDP 5140 over USB or adb xnuhost.log)
//!   iosport ctl           # USB command server (UDP 5141)
//!   iosport phone         # Stage and check images over adb

use clap::{Parser, Subcommand};
use anyhow::{Result, Context};
use std::net::{UdpSocket, SocketAddr};
use std::time::Duration;
use std::io::{self, Read, Write};
use std::process::Command;

#[derive(Parser)]
#[command(name = "iosport", version, about = "Unified debug CLI for OnePlus 12 iOS port")]
struct Cli {
    #[command(subcommand)]
    command: Commands,
}

#[derive(Subcommand)]
enum Commands {
    /// Capture and decode boot log from device
    #[command(alias = "bl")]
    BootLog {
        /// Device IP (for USB Ethernet gadget)
        #[arg(long, default_value = "192.168.7.2")]
        ip: String,
        /// UDP port for bootlog stream
        #[arg(long, default_value = "5140")]
        port: u16,
        /// Output file (default: stdout)
        #[arg(short, long)]
        output: Option<String>,
        /// Decode NBLD frames from bootlog read
        #[arg(long)]
        decode: bool,
    },

    /// Fetch and symbolize last panic
    Panic {
        /// Device IP
        #[arg(long, default_value = "192.168.7.2")]
        ip: String,
        /// Path to kernel.dSYM or unstripped kernel.macho for symbolication
        #[arg(long)]
        kernel: Option<String>,
        /// Output file
        #[arg(short, long)]
        output: Option<String>,
    },

    /// Live console stream
    #[command(alias = "console")]
    Log {
        /// Device IP
        #[arg(long, default_value = "192.168.7.2")]
        ip: String,
        /// UDP port (5140 for native, adb for hosted)
        #[arg(long, default_value = "5140")]
        port: u16,
        /// Follow continuously
        #[arg(short, long)]
        follow: bool,
        /// Use adb instead of USB (for OneiOS hosted boot)
        #[arg(long)]
        adb: bool,
        /// ADB serial
        #[arg(long)]
        serial: Option<String>,
    },

    /// USB command server (UDP 5141)
    Ctl {
        /// Device IP
        #[arg(long, default_value = "192.168.7.2")]
        ip: String,
        /// UDP port
        #[arg(long, default_value = "5141")]
        port: u16,
        /// Command to send (ping, reboot, bootloader, recovery, poweroff, bootlog, settime)
        #[arg(value_enum)]
        command: CtlCommand,
        /// Argument for bootlog read: <block> <count>
        #[arg(num_args = 2, value_delimiter = ' ')]
        bootlog_args: Option<Vec<u32>>,
    },

    /// Stage and check images over adb
    Phone {
        /// ADB serial
        #[arg(long)]
        serial: Option<String>,
        /// Subcommand
        #[command(subcommand)]
        action: PhoneAction,
    },
}

#[derive(clap::ValueEnum, Clone, Debug)]
enum CtlCommand {
    Ping,
    Reboot,
    Bootloader,
    Recovery,
    Poweroff,
    Bootlog,
    Settime,
}

#[derive(Subcommand)]
enum PhoneAction {
    /// Stage boot image to device
    Stage {
        /// Path to boot.img
        #[arg(value_name = "BOOT_IMG")]
        path: String,
    },
    /// Check staged image
    Check,
    /// Reboot to fastboot
    RebootFastboot,
    /// Get device info
    Info,
}

#[tokio::main]
async fn main() -> Result<()> {
    let cli = Cli::parse();

    match cli.command {
        Commands::BootLog { ip, port, output, decode } => {
            cmd_bootlog(ip, port, output, decode).await
        }
        Commands::Panic { ip, kernel, output } => {
            cmd_panic(ip, kernel, output).await
        }
        Commands::Log { ip, port, follow, adb, serial } => {
            cmd_log(ip, port, follow, adb, serial).await
        }
        Commands::Ctl { ip, port, command, bootlog_args } => {
            cmd_ctl(ip, port, command, bootlog_args).await
        }
        Commands::Phone { serial, action } => {
            cmd_phone(serial, action).await
        }
    }
}

// ─── Boot Log Capture ────────────────────────────────────────────────────

async fn cmd_bootlog(ip: String, port: u16, output: Option<String>, decode: bool) -> Result<()> {
    let addr: SocketAddr = format!("{}:{}", ip, port).parse()?;
    let socket = UdpSocket::bind("0.0.0.0:0")?;
    socket.connect(addr)?;
    socket.set_read_timeout(Some(Duration::from_secs(30)))?;

    // Send "log" command to start stream
    socket.send(b"log")?;

    let mut buf = vec![0u8; 65536];
    let mut out: Box<dyn Write> = if let Some(path) = output {
        Box::new(std::fs::File::create(path)?)
    } else {
        Box::new(io::stdout())
    };

    println!("Listening for bootlog on {}:{}...", ip, port);

    loop {
        match socket.recv(&mut buf) {
            Ok(n) => {
                if decode {
                    // Try to decode NBLD frames
                    let mut i = 0;
                    while i + 16 <= n {
                        if &buf[i..i+4] == b"NBLD" {
                            let block = u32::from_le_bytes([buf[i+4], buf[i+5], buf[i+6], buf[i+7]]);
                            let offset = u32::from_le_bytes([buf[i+8], buf[i+9], buf[i+10], buf[i+11]]);
                            let len = u32::from_le_bytes([buf[i+12], buf[i+13], buf[i+14], buf[i+15]]);
                            println!("[NBLD] block={} offset={} len={}", block, offset, len);
                            i += 16 + len as usize;
                        } else {
                            // Regular syslog line
                            let line = String::from_utf8_lossy(&buf[i..n]);
                            print!("{}", line);
                            break;
                        }
                    }
                } else {
                    out.write_all(&buf[..n])?;
                    out.flush()?;
                }
            }
            Err(e) => {
                if e.kind() == io::ErrorKind::WouldBlock || e.kind() == io::ErrorKind::TimedOut {
                    continue;
                }
                return Err(e.into());
            }
        }
    }
}

// ─── Panic Fetch & Symbolize ──────────────────────────────────────────────

async fn cmd_panic(ip: String, kernel: Option<String>, output: Option<String>) -> Result<()> {
    // Fetch panic via USB command server or adb
    // For native boot: send "bootlog" command to get panic slot
    // For hosted boot: use oneios-tool via adb

    if let Some(kernel_path) = kernel {
        println!("Symbolizing with kernel: {}", kernel_path);
        // Use oneios-ksym or addr2line
    }

    println!("Panic fetch not yet implemented");
    Ok(())
}

// ─── Live Console ─────────────────────────────────────────────────────────

async fn cmd_log(ip: String, port: u16, follow: bool, adb: bool, serial: Option<String>) -> Result<()> {
    if adb {
        // Use adb to tail xnuhost.log or dmesg
        let mut cmd = Command::new("adb");
        if let Some(s) = serial {
            cmd.args(["-s", &s]);
        }
        cmd.args(["shell", "tail", "-f", "/data/local/tmp/oneios/logs/xnuhost.log"]);
        let mut child = cmd.spawn()?;
        child.wait()?;
    } else {
        // UDP 5140 stream
        let addr: SocketAddr = format!("{}:{}", ip, port).parse()?;
        let socket = UdpSocket::bind("0.0.0.0:0")?;
        socket.connect(addr)?;
        socket.send(b"log")?;

        let mut buf = vec![0u8; 65536];
        println!("Console stream from {}:{} (Ctrl+C to exit)", ip, port);

        loop {
            match socket.recv(&mut buf) {
                Ok(n) => {
                    let line = String::from_utf8_lossy(&buf[..n]);
                    print!("{}", line);
                    io::stdout().flush()?;
                }
                Err(e) => {
                    if e.kind() == io::ErrorKind::WouldBlock {
                        continue;
                    }
                    return Err(e.into());
                }
            }
        }
    }
    Ok(())
}

// ─── USB Command Server ───────────────────────────────────────────────────

async fn cmd_ctl(ip: String, port: u16, command: CtlCommand, bootlog_args: Option<Vec<u32>>) -> Result<()> {
    let addr: SocketAddr = format!("{}:{}", ip, port).parse()?;
    let socket = UdpSocket::bind("0.0.0.0:0")?;
    socket.connect(addr)?;
    socket.set_read_timeout(Some(Duration::from_secs(5)))?;

    let cmd_str = match command {
        CtlCommand::Ping => "ping".to_string(),
        CtlCommand::Reboot => "reboot".to_string(),
        CtlCommand::Bootloader => "bootloader".to_string(),
        CtlCommand::Recovery => "recovery".to_string(),
        CtlCommand::Poweroff => "poweroff".to_string(),
        CtlCommand::Bootlog => {
            if let Some(args) = bootlog_args {
                if args.len() == 2 {
                    format!("bootlog read {} {}", args[0], args[1])
                } else {
                    "bootlog".to_string()
                }
            } else {
                "bootlog".to_string()
            }
        }
        CtlCommand::Settime => {
            // Current time
            let now = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH)?.as_secs();
            format!("settime {} 0", now)
        }
    };

    println!("Sending command: {}", cmd_str);
    socket.send(cmd_str.as_bytes())?;

    let mut buf = [0u8; 4096];
    match socket.recv(&mut buf) {
        Ok(n) => {
            let reply = String::from_utf8_lossy(&buf[..n]);
            println!("Reply: {}", reply);
        }
        Err(e) => {
            println!("No reply (timeout or error): {}", e);
        }
    }

    Ok(())
}

// ─── Phone Staging ────────────────────────────────────────────────────────

async fn cmd_phone(serial: Option<String>, action: PhoneAction) -> Result<()> {
    let mut adb = Command::new("adb");
    if let Some(s) = serial {
        adb.args(["-s", &s]);
    }

    match action {
        PhoneAction::Stage { path } => {
            println!("Staging {} to device...", path);
            adb.args(["push", &path, "/data/local/tmp/boot.img"]);
            let status = adb.status()?;
            if status.success() {
                println!("Staged successfully");
            }
        }
        PhoneAction::Check => {
            adb.args(["shell", "ls", "-la", "/data/local/tmp/boot.img"]);
            adb.status()?;
        }
        PhoneAction::RebootFastboot => {
            adb.args(["reboot", "bootloader"]);
            adb.status()?;
        }
        PhoneAction::Info => {
            adb.args(["shell", "getprop", "ro.product.model"]);
            adb.args(["shell", "getprop", "ro.product.device"]);
            adb.args(["shell", "getprop", "ro.soc.model"]);
            adb.status()?;
        }
    }
    Ok(())
}