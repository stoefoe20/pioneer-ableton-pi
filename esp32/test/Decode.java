// Verify synthetic ESP32 frames against the same Beat Link decoder as the Pi.
// Only used for CI. No Java or Open Beat Control runs on the ESP.
import java.net.DatagramPacket;
import java.net.InetAddress;
import org.deepsymmetry.beatlink.Beat;
import org.deepsymmetry.beatlink.CdjStatus;
import org.deepsymmetry.beatlink.DeviceAnnouncement;

class Decode {
    static DatagramPacket frame(int length, int port) throws Exception {
        byte[] bytes = System.in.readNBytes(length);
        assert bytes.length == length;
        return new DatagramPacket(bytes, length, InetAddress.getByName("169.254.1.2"), port);
    }
    public static void main(String[] args) throws Exception {
        DeviceAnnouncement hello = new DeviceAnnouncement(frame(54, 50000));
        assert hello.getDeviceNumber() == 4;
        assert hello.getDeviceName().equals("LinkBridge-ESP");
        for (int i=1; i<=4; i++) {
            Beat b = new Beat(frame(96, 50001));
            assert b.getDeviceNumber() == 4;
            assert b.getBeatWithinBar() == i;
            assert b.getBpm() == 12825;
            assert Math.abs(b.getEffectiveTempo() - 128.25) < 0.001;
        }
        CdjStatus s = new CdjStatus(frame(284, 50002));
        assert s.getDeviceNumber() == 4 && s.isPlaying() && s.isTempoMaster();
        assert s.getDeviceMasterIsBeingYieldedTo() == 1;
        assert s.getBeatNumber() == 19 && s.getBeatWithinBar() == 3;
        assert s.getBpm() == 12825 && Math.abs(s.getEffectiveTempo() - 128.25) < 0.001;
        assert s.getPacketNumber() == 23 && s.getSyncNumber() == 7;
        assert System.in.read() == -1;
        System.out.println("Beat Link recognizes virtual player, grid, tempo, master and handoff");
    }
}
