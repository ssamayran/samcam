package com.samcam.companion.net

import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.net.wifi.WifiManager
import android.os.Build
import android.util.Log
import com.samcam.companion.protocol.WireTypes
import org.json.JSONObject
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.Inet4Address
import java.net.NetworkInterface
import java.util.concurrent.atomic.AtomicBoolean

data class WifiLinkInfo(
    val ssidOrType: String,
    val ipAddress: String,
    val rssiDbm: Int,
    val linkSpeedMbps: Int,
    val wifiStandard: String
)

class DiscoveryManager(
    private val context: Context,
    private val deviceId: String,
    private val deviceName: String,
    private val pinCode: String
) {
    companion object {
        private const val TAG = "SamcamDiscovery"
        private const val SERVICE_TYPE = "_samcam._tcp."
    }

    private val nsdManager = context.getSystemService(Context.NSD_SERVICE) as NsdManager
    private var regListener: NsdManager.RegistrationListener? = null
    private val udpRunning = AtomicBoolean(false)
    private var udpThread: Thread? = null
    private var udpSocket: DatagramSocket? = null

    fun getWifiInfo(): WifiLinkInfo {
        val ip = getLocalIpv4()
        val wm = context.applicationContext.getSystemService(Context.WIFI_SERVICE) as? WifiManager
        val cm = context.getSystemService(Context.CONNECTIVITY_SERVICE) as? ConnectivityManager
        var rssi = -50
        var speed = 0
        var std = "Wi-Fi"

        val activeNet = cm?.activeNetwork
        val caps = cm?.getNetworkCapabilities(activeNet)
        val hasWifi = caps?.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) == true

        if (hasWifi && wm != null) {
            @Suppress("DEPRECATION")
            val info = wm.connectionInfo
            if (info != null) {
                rssi = info.rssi
                speed = info.linkSpeed
                if (Build.VERSION.SDK_INT >= 30) {
                    std = when (info.wifiStandard) {
                        6 -> "Wi-Fi 6 (802.11ax)"
                        5 -> "Wi-Fi 5 (802.11ac)"
                        4 -> "Wi-Fi 4 (802.11n)"
                        else -> if (info.frequency > 4900) "Wi-Fi 5/6 (5GHz)" else "Wi-Fi (2.4GHz)"
                    }
                } else {
                    std = if (info.frequency > 4900) "Wi-Fi 5 (5GHz)" else "Wi-Fi (2.4GHz)"
                }
            }
        }
        return WifiLinkInfo(
            ssidOrType = if (hasWifi) "Wi-Fi LAN" else "No Wi-Fi",
            ipAddress = ip,
            rssiDbm = rssi,
            linkSpeedMbps = speed,
            wifiStandard = std
        )
    }

    fun getLocalIpv4(): String {
        return try {
            val ifaces = NetworkInterface.getNetworkInterfaces()
            for (ni in ifaces) {
                if (!ni.isUp || ni.isLoopback) continue
                for (addr in ni.inetAddresses) {
                    if (addr is Inet4Address && !addr.isLoopbackAddress) {
                        val host = addr.hostAddress ?: continue
                        if (!host.startsWith("169.254.")) return host
                    }
                }
            }
            "127.0.0.1"
        } catch (_: Exception) {
            "127.0.0.1"
        }
    }

    fun start() {
        registerNsd()
        startUdpDiscoveryResponder()
    }

    private fun registerNsd() {
        try {
            val info = NsdServiceInfo().apply {
                serviceName = "SAMCAM-$deviceName"
                serviceType = SERVICE_TYPE
                port = WireTypes.TCP_PORT
                setAttribute("id", deviceId)
                setAttribute("model", Build.MODEL)
                setAttribute("name", deviceName)
            }
            val listener = object : NsdManager.RegistrationListener {
                override fun onServiceRegistered(serviceInfo: NsdServiceInfo) {
                    Log.i(TAG, "NSD registered: ${serviceInfo.serviceName}")
                }
                override fun onRegistrationFailed(serviceInfo: NsdServiceInfo, errorCode: Int) {
                    Log.w(TAG, "NSD registration failed: $errorCode")
                }
                override fun onServiceUnregistered(serviceInfo: NsdServiceInfo) {}
                override fun onUnregistrationFailed(serviceInfo: NsdServiceInfo, errorCode: Int) {}
            }
            regListener = listener
            nsdManager.registerService(info, NsdManager.PROTOCOL_DNS_SD, listener)
        } catch (e: Exception) {
            Log.w(TAG, "NSD register exception: ${e.message}")
        }
    }

    private fun startUdpDiscoveryResponder() {
        if (udpRunning.get()) return
        udpRunning.set(true)
        udpThread = Thread({
            try {
                val sock = DatagramSocket(WireTypes.UDP_DISCOVERY_PORT).apply {
                    broadcast = true
                    reuseAddress = true
                }
                udpSocket = sock
                val buf = ByteArray(1024)
                while (udpRunning.get()) {
                    val pkt = DatagramPacket(buf, buf.size)
                    sock.receive(pkt)
                    val msg = String(pkt.data, 0, pkt.length).trim()
                    if (msg.startsWith("SAMCAM_DISCOVER")) {
                        val wifi = getWifiInfo()
                        val resp = JSONObject().apply {
                            put("type", "SAMCAM_DEVICE")
                            put("deviceId", deviceId)
                            put("deviceName", deviceName)
                            put("manufacturer", Build.MANUFACTURER)
                            put("model", Build.MODEL)
                            put("ip", wifi.ipAddress)
                            put("port", WireTypes.TCP_PORT)
                            put("rssi", wifi.rssiDbm)
                            put("linkMbps", wifi.linkSpeedMbps)
                            put("wifiStandard", wifi.wifiStandard)
                        }.toString().toByteArray(Charsets.UTF_8)
                        val reply = DatagramPacket(resp, resp.size, pkt.address, pkt.port)
                        sock.send(reply)
                    }
                }
            } catch (e: Exception) {
                if (udpRunning.get()) Log.w(TAG, "UDP discovery stopped: ${e.message}")
            }
        }, "SamcamUdpDiscovery").apply { start() }
    }

    fun stop() {
        udpRunning.set(false)
        try {
            udpSocket?.close()
        } catch (_: Exception) {
        }
        udpSocket = null
        try {
            udpThread?.join(300)
        } catch (_: Exception) {
        }
        udpThread = null
        try {
            regListener?.let { nsdManager.unregisterService(it) }
        } catch (_: Exception) {
        }
        regListener = null
    }
}
