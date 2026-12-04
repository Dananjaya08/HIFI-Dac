using System.IO.Ports;
using System.Management;
using System.Text.RegularExpressions;

namespace HifiDac.Control.Transport;

public sealed record SerialPortOption(string PortName, string Description, string PnpDeviceId);

public static class SerialPortCatalog
{
    private const string CdcHardwareId = "VID_303A&PID_8104";
    private static readonly Regex PortNamePattern = new(
        @"\((COM\d+)\)",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant | RegexOptions.Compiled);

    public static IReadOnlyList<SerialPortOption> FindCdcPorts()
    {
        using var searcher = new ManagementObjectSearcher(
            "SELECT DeviceID, Name, PNPDeviceID FROM Win32_PnPEntity WHERE PNPClass='Ports'");
        using var devices = searcher.Get();

        return devices
            .Cast<ManagementObject>()
            .Select(device =>
            {
                var name = device["Name"]?.ToString() ?? string.Empty;
                var portName = ParsePortName(name);
                return portName is null
                    ? null
                    : new SerialPortOption(
                        portName,
                        name,
                        device["PNPDeviceID"]?.ToString() ?? string.Empty);
            })
            .OfType<SerialPortOption>()
            .Where(port => port.PortName.StartsWith("COM", StringComparison.OrdinalIgnoreCase) &&
                           IsCdcDeviceId(port.PnpDeviceId))
            .OrderBy(port => port.PortName, StringComparer.OrdinalIgnoreCase)
            .ToArray();
    }

    internal static bool IsCdcDeviceId(string pnpDeviceId) =>
        pnpDeviceId.Contains(CdcHardwareId, StringComparison.OrdinalIgnoreCase);

    internal static string? ParsePortName(string? deviceName)
    {
        if (string.IsNullOrWhiteSpace(deviceName))
        {
            return null;
        }

        var match = PortNamePattern.Match(deviceName);
        return match.Success ? match.Groups[1].Value.ToUpperInvariant() : null;
    }

    public static IReadOnlyList<string> GetManualPortNames()
    {
        return SerialPort.GetPortNames()
            .OrderBy(portName => portName, StringComparer.OrdinalIgnoreCase)
            .ToArray();
    }
}
