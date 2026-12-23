use crate::engine_ffi::NativeEngine;
use futures_util::SinkExt;
use std::sync::Arc;
use tokio::net::TcpListener;
use tokio::sync::watch;
use tokio_tungstenite::{accept_async, tungstenite::Message};

pub fn start_preview_ws_server(engine: Arc<NativeEngine>) -> u16 {
    let std_listener = std::net::TcpListener::bind("127.0.0.1:0").expect("Failed binding preview WS");
    std_listener.set_nonblocking(true).ok();
    let port = std_listener.local_addr().map(|a| a.port()).unwrap_or(0);
    let (tx, _) = watch::channel::<Arc<Vec<u8>>>(Arc::new(Vec::new()));

    // Latest-frame publisher: always overwrites with newest frame so preview never queues stale frames
    let tx_pump = tx.clone();
    std::thread::spawn(move || {
        let mut last_seq = 0u64;
        let mut rgba_buf = vec![0u8; 3840 * 2160 * 4];
        loop {
            if tx_pump.receiver_count() > 0 {
                if let Some((w, h)) = engine.copy_preview_rgba(&mut last_seq, &mut rgba_buf) {
                    let byte_len = (w as usize) * (h as usize) * 4;
                    let mut packet = Vec::with_capacity(8 + byte_len);
                    packet.extend_from_slice(&w.to_le_bytes());
                    packet.extend_from_slice(&h.to_le_bytes());
                    packet.extend_from_slice(&rgba_buf[..byte_len]);
                    let _ = tx_pump.send(Arc::new(packet));
                }
            }
            std::thread::sleep(std::time::Duration::from_millis(4));
        }
    });

    tauri::async_runtime::spawn(async move {
        let Ok(listener) = TcpListener::from_std(std_listener) else { return };
        while let Ok((stream, _)) = listener.accept().await {
            let _ = stream.set_nodelay(true);
            let mut rx = tx.subscribe();
            tokio::spawn(async move {
                if let Ok(mut ws) = accept_async(stream).await {
                    while rx.changed().await.is_ok() {
                        let frame = rx.borrow_and_update().clone();
                        if frame.len() < 8 {
                            continue;
                        }
                        if ws.send(Message::Binary((*frame).clone().into())).await.is_err() {
                            break;
                        }
                    }
                }
            });
        }
    });

    port
}
