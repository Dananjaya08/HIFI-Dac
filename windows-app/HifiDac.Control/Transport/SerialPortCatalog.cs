using System.IO.Ports;
using System.Management;

namespace HifiDac.Control.Transport;

public sealed record SerialPortOption(string PortName, string Description, string PnpDeviceId);

public static class SerialPortCatalog
{
    private const string CdcHardwareId = "VID_303A&PID_8104";

    public static IReadOnlyList<SerialPortOption> FindCdcPorts()
    {
        using var searcher = new ManagementObjectSearcher(
            "SELECT DeviceID, Name, PNPDeviceID FROM Win32_PnPEntity WHERE PNPClass='Ports'");
        using var devices = searcher.Get();

        return devices
            .Cast<ManagementObject>()
            .Select(device => new SerialPortOption(
                device["DeviceID"]?.ToString() ?? string.Empty,
                device["Name"]?.ToString() ?? string.Empty,
                device["PNPDeviceID"]?.ToString() ?? string.Empty))
            .Where(port => port.PortName.StartsWith("COM", StringComparison.OrdinalIgnoreCase) &&
                           IsCdcDeviceId(port.PnpDeviceId))
            .OrderBy(port => port.PortName, StringComparer.OrdinalIgnoreCase)
            .ToArray();
    }

    internal static bool IsCdcDeviceId(string pnpDeviceId) =>
        pnpDeviceId.Contains(CdcHardwareId, StringComparison.OrdinalIgnoreCase);

    public static IReadOnlyList<string> GetManualPortNames()
    {
        return SerialPort.GetPortNames()
            .OrderBy(portName => portName, StringComparer.OrdinalIgnoreCase)
            .ToArray();
    }
}
