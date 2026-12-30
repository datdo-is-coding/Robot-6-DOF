/// SF-Motion binary USB CDC / CAN protocol codec (`0xA5A5 | len | com_type | node_id | addr | data...`).
pub const FRAME_HEADER: u16 = 0xA5A5;
pub const MAX_PAYLOAD: usize = 32;
pub const MAX_PLOTTER_LINES: usize = 10;

pub const COM_RESPONSE: u8 = 0x00;
pub const COM_READ: u8 = 0x01;
pub const COM_WRITE: u8 = 0x02;
pub const COM_ENABLE_STREAMING: u8 = 0x03;
pub const COM_DISABLE_STREAMING: u8 = 0x04;
pub const COM_STREAMING: u8 = 0x05;

pub const FW_VERSION: [u8; 3] = [0, 2, 0];

#[derive(Copy, Clone, Debug, Eq, PartialEq)]
pub struct Frame {
    pub com_type: u8,
    pub node_id: u8,
    pub addr: u8,
    pub data: [u8; MAX_PAYLOAD],
    pub data_len: usize,
}

impl Frame {
    pub fn encode_usb(&self, out: &mut [u8; 36]) -> Option<usize> {
        let payload_len = 3 + self.data_len;
        if payload_len > MAX_PAYLOAD || self.data_len > self.data.len() {
            return None;
        }
        let hdr = FRAME_HEADER.to_le_bytes();
        out[0] = hdr[0];
        out[1] = hdr[1];
        out[2] = payload_len as u8;
        out[3] = self.com_type;
        out[4] = self.node_id;
        out[5] = self.addr;
        out[6..6 + self.data_len].copy_from_slice(&self.data[..self.data_len]);
        Some(6 + self.data_len)
    }

    pub fn response_i8(node_id: u8, addr: u8, status: i8) -> Self {
        let mut data = [0u8; MAX_PAYLOAD];
        data[0] = status as u8;
        Self {
            com_type: COM_RESPONSE,
            node_id,
            addr,
            data,
            data_len: 1,
        }
    }

    pub fn response_bytes(node_id: u8, addr: u8, bytes: &[u8]) -> Self {
        let mut data = [0u8; MAX_PAYLOAD];
        let n = bytes.len().min(MAX_PAYLOAD - 3);
        data[..n].copy_from_slice(&bytes[..n]);
        Self {
            com_type: COM_RESPONSE,
            node_id,
            addr,
            data,
            data_len: n,
        }
    }

    pub fn streaming_f32(node_id: u8, addr: u8, val: f32) -> Self {
        let mut data = [0u8; MAX_PAYLOAD];
        data[..4].copy_from_slice(&val.to_le_bytes());
        Self {
            com_type: COM_STREAMING,
            node_id,
            addr,
            data,
            data_len: 4,
        }
    }
}

/// Streaming byte parser tolerant to fragmented USB OUT packets.
pub struct FrameDecoder {
    buf: [u8; 64],
    len: usize,
}

impl FrameDecoder {
    pub const fn new() -> Self {
        Self {
            buf: [0; 64],
            len: 0,
        }
    }

    pub fn push_and_pop<F: FnMut(Frame)>(&mut self, bytes: &[u8], mut on_frame: F) {
        for &b in bytes {
            if self.len < self.buf.len() {
                self.buf[self.len] = b;
                self.len += 1;
            } else {
                self.len = 0;
            }
            while self.len >= 3 {
                if self.buf[0] != 0xA5 {
                    self.shift_left(1);
                    continue;
                }
                if self.buf[1] != 0xA5 {
                    self.shift_left(1);
                    continue;
                }
                let plen = self.buf[2] as usize;
                if plen < 3 || plen > MAX_PAYLOAD {
                    // Shift by 1 so overlapping `0xA5 0xA5 0xA5` keeps the real header.
                    self.shift_left(1);
                    continue;
                }
                let total = 3 + plen;
                if self.len < total {
                    break;
                }
                let mut data = [0u8; MAX_PAYLOAD];
                let dlen = plen - 3;
                data[..dlen].copy_from_slice(&self.buf[6..total]);
                let frame = Frame {
                    com_type: self.buf[3],
                    node_id: self.buf[4],
                    addr: self.buf[5],
                    data,
                    data_len: dlen,
                };
                self.shift_left(total);
                on_frame(frame);
            }
        }
    }

    fn shift_left(&mut self, n: usize) {
        if n >= self.len {
            self.len = 0;
            return;
        }
        let rem = self.len - n;
        self.buf.copy_within(n..self.len, 0);
        self.len = rem;
    }
}

pub fn is_streamable_addr(addr: u8) -> bool {
    addr == 42 || (54..=79).contains(&addr)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn roundtrip_fragmented_usb_frames() {
        let f = Frame::streaming_f32(0, 79, 24.5);
        let mut wire = [0u8; 36];
        let n = f.encode_usb(&mut wire).unwrap();
        assert_eq!(n, 10);
        assert_eq!(&wire[..3], &[0xA5, 0xA5, 7]);

        let mut dec = FrameDecoder::new();
        let mut got = None;
        dec.push_and_pop(&[0x00, 0xA5], |fr| got = Some(fr));
        assert!(got.is_none());
        dec.push_and_pop(&wire[..4], |fr| got = Some(fr));
        assert!(got.is_none());
        dec.push_and_pop(&wire[4..n], |fr| got = Some(fr));
        let fr = got.unwrap();
        assert_eq!(fr.com_type, COM_STREAMING);
        assert_eq!(fr.addr, 79);
        assert_eq!(f32::from_le_bytes(fr.data[..4].try_into().unwrap()), 24.5);
    }
}
