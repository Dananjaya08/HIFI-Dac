using System.Text.Json;
using HifiDac.Control.Protocol;
using Xunit;

namespace HifiDac.Control.Tests;

public sealed class CdcProtocolTests
{
    [Fact]
    public void ParsesFullStateIncludingSampleRateAndAllBands()
    {
        var bands = Enumerable.Range(0, 15)
            .Select(index => new { b = index, t = 0, f = 100.0 + index, g = 1.5, q = 1.2, en = true });
        var json = JsonSerializer.Serialize(new
        {
            ok = true,
            sr = 44_100,
            bits = 24,
            streaming = true,
            vol_db = -6.0,
            mute = 0,
            preset = 2,
            preset_name = "Test",
            preamp = -3.0,
            stage = new { en = true, width = 1.1, crossfeed = 0.2 },
            peq = bands
        });

        var response = Assert.IsType<StateResponse>(CdcProtocol.ParseResponse(json));

        Assert.Equal(44_100, response.State.SampleRate);
        Assert.Equal(15, response.State.Bands.Count);
        Assert.Equal(14, response.State.Bands[14].Index);
        Assert.Equal(-3.0, response.State.PreampDb);
        Assert.Equal(0.2, response.State.Stage.Crossfeed);
    }

    [Fact]
    public void ParsesDeviceErrorCode()
    {
        var error = Assert.Throws<CdcProtocolException>(
            () => CdcProtocol.ParseResponse("""{"ok":false,"err":"invalid_band"}"""));

        Assert.Equal("invalid_band", error.ErrorCode);
    }

    [Fact]
    public void BandRequestAlwaysContainsEveryEditableField()
    {
        var json = CdcProtocol.SetBandRequest(new EqBand(3, 2, 1_000, -2.5, 1.4, true));
        using var document = JsonDocument.Parse(json);
        var root = document.RootElement;

        Assert.Equal("set_peq", root.GetProperty("cmd").GetString());
        Assert.Equal(3, root.GetProperty("band").GetInt32());
        Assert.Equal(2, root.GetProperty("type").GetInt32());
        Assert.Equal(1_000, root.GetProperty("freq").GetDouble());
        Assert.Equal(-2.5, root.GetProperty("gain").GetDouble());
        Assert.Equal(1.4, root.GetProperty("q").GetDouble());
        Assert.True(root.GetProperty("en").GetBoolean());
    }
}
