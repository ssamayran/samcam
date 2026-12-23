package com.samcam.server;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;

public final class WireCodec {
    public static final byte HANDSHAKE_REQ = 0x01;
    public static final byte HANDSHAKE_RESP = 0x02;
    public static final byte VIDEO_FRAME = 0x10;
    public static final byte AUDIO_FRAME = 0x11;
    public static final byte SEG_MASK_FRAME = 0x12;
    public static final byte CONTROL_CMD = 0x20;
    public static final byte TELEMETRY_PUSH = 0x21;
    public static final byte PING = 0x30;
    public static final byte PONG = 0x31;

    public static final int DEFAULT_TCP_PORT = 27183;
    public static final String LOCAL_ABSTRACT_SOCKET = "samcam";

    public static final class Packet {
        public final byte type;
        public final long ptsUs;
        public final byte[] payload;

        public Packet(byte type, long ptsUs, byte[] payload) {
            this.type = type;
            this.ptsUs = ptsUs;
            this.payload = payload;
        }
    }

    private WireCodec() {}

    public static void writePacket(DataOutputStream out, byte type, long ptsUs, byte[] payload) throws IOException {
        synchronized (out) {
            out.writeByte(type & 0xFF);
            out.writeInt(payload.length);
            out.writeLong(ptsUs);
            if (payload.length > 0) {
                out.write(payload, 0, payload.length);
            }
            out.flush();
        }
    }

    public static void writeVideoPacket(
        DataOutputStream out,
        long ptsUs,
        boolean isKeyframe,
        boolean isHevc,
        int width,
        int height,
        byte[] nalBytes
    ) throws IOException {
        int flags = (isKeyframe ? 1 : 0) | (isHevc ? 2 : 0);
        synchronized (out) {
            out.writeByte(VIDEO_FRAME & 0xFF);
            out.writeInt(5 + nalBytes.length);
            out.writeLong(ptsUs);
            out.writeByte(flags & 0xFF);
            out.writeShort(width);
            out.writeShort(height);
            out.write(nalBytes, 0, nalBytes.length);
            out.flush();
        }
    }

    public static void writeAudioPacket(
        DataOutputStream out,
        long ptsUs,
        int sampleRate,
        int channels,
        byte[] pcmBytes,
        int pcmLen
    ) throws IOException {
        synchronized (out) {
            out.writeByte(AUDIO_FRAME & 0xFF);
            out.writeInt(5 + pcmLen);
            out.writeLong(ptsUs);
            out.writeInt(sampleRate);
            out.writeByte(channels & 0xFF);
            out.write(pcmBytes, 0, pcmLen);
            out.flush();
        }
    }

    public static Packet readPacket(DataInputStream in) throws IOException {
        byte type = in.readByte();
        int len = in.readInt();
        if (len < 0 || len > 32 * 1024 * 1024) {
            throw new IOException("Invalid packet length: " + len);
        }
        long ptsUs = in.readLong();
        byte[] payload = new byte[len];
        if (len > 0) {
            in.readFully(payload);
        }
        return new Packet(type, ptsUs, payload);
    }
}
