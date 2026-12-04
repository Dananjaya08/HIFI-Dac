using System.Text;
using System.Text.Json;

namespace HifiDac.Control.Protocol;

public static class CdcProtocol
{
    public static string GetStateRequest => WriteRequest(writer => writer.WriteString("cmd", "get_state"));

    public static string ListPresetsRequest => WriteRequest(writer => writer.WriteString("cmd", "list_presets"));

    public static string SetBandRequest(EqBand band)
    {
        ValidateBand(band);
        return WriteRequest(writer =>
        {
            writer.WriteString("cmd", "set_peq");
            writer.WriteNumber("band", band.Index);
            writer.WriteNumber("type", band.Type);
            writer.WriteNumber("freq", band.FrequencyHz);
            writer.WriteNumber("gain", band.GainDb);
            writer.WriteNumber("q", band.Q);
            writer.WriteBoolean("en", band.Enabled);
        });
    }

    public static string SetPreampRequest(double gainDb)
    {
        if (!double.IsFinite(gainDb) || gainDb is < -18.0 or > 6.0)
        {
            throw new ArgumentOutOfRangeException(nameof(gainDb), "Preamp must be between -18 and +6 dB.");
        }

        return WriteRequest(writer =>
        {
            writer.WriteString("cmd", "set_preamp");
            writer.WriteNumber("gain", gainDb);
        });
    }

    public static string SetStageRequest(StageSettings stage)
    {
        ValidateStage(stage);
        return WriteRequest(writer =>
        {
            writer.WriteString("cmd", "set_stage");
            writer.WriteBoolean("en", stage.Enabled);
            writer.WriteNumber("width", stage.Width);
            writer.WriteNumber("crossfeed", stage.Crossfeed);
        });
    }

    public static string LoadPresetRequest(int id)
    {
        ValidatePresetId(id);
        return WriteRequest(writer =>
        {
            writer.WriteString("cmd", "load_preset");
            writer.WriteNumber("id", id);
        });
    }

    public static string SavePresetRequest(int id, string? name = null)
    {
        ValidatePresetId(id);
        return WriteRequest(writer =>
        {
            writer.WriteString("cmd", "save_preset");
            writer.WriteNumber("id", id);
            if (!string.IsNullOrWhiteSpace(name))
            {
                writer.WriteString("name", name);
            }
        });
    }

    public static CdcResponse ParseResponse(string json)
    {
        using var document = JsonDocument.Parse(json);
        var root = document.RootElement;
        if (root.ValueKind != JsonValueKind.Object ||
            !root.TryGetProperty("ok", out var okElement) ||
            okElement.ValueKind is not (JsonValueKind.True or JsonValueKind.False))
        {
            throw new InvalidDataException("CDC response must be a JSON object with a boolean 'ok' field.");
        }

        if (!okElement.GetBoolean())
        {
            var errorCode = root.TryGetProperty("err", out var errorElement) &&
                            errorElement.ValueKind == JsonValueKind.String
                ? errorElement.GetString()
                : null;
            throw new CdcProtocolException(errorCode ?? "unknown_error");
        }

        if (root.TryGetProperty("sr", out _))
        {
            return new StateResponse(ParseState(root));
        }

        if (root.TryGetProperty("presets", out _))
        {
            return ParsePresetList(root);
        }

        return new AckResponse();
    }

    public static void ValidateBand(EqBand band)
    {
        ArgumentNullException.ThrowIfNull(band);
        if (band.Index is < 0 or >= 15)
        {
            throw new ArgumentOutOfRangeException(nameof(band), "Band index must be between 0 and 14.");
        }
        if (band.Type is < 0 or > 4)
        {
            throw new ArgumentOutOfRangeException(nameof(band), "Band type must be between 0 and 4.");
        }
        if (!double.IsFinite(band.FrequencyHz) || band.FrequencyHz is < 20.0 or > 20_000.0)
        {
            throw new ArgumentOutOfRangeException(nameof(band), "Frequency must be between 20 and 20000 Hz.");
        }
        if (!double.IsFinite(band.GainDb) || band.GainDb is < -12.0 or > 12.0)
        {
            throw new ArgumentOutOfRangeException(nameof(band), "Gain must be between -12 and +12 dB.");
        }
        if (!double.IsFinite(band.Q) || band.Q is < 0.3 or > 10.0)
        {
            throw new ArgumentOutOfRangeException(nameof(band), "Q must be between 0.3 and 10.");
        }
    }

    public static void ValidateStage(StageSettings stage)
    {
        ArgumentNullException.ThrowIfNull(stage);
        if (!double.IsFinite(stage.Width) || stage.Width is < 0.0 or > 1.6)
        {
            throw new ArgumentOutOfRangeException(nameof(stage), "Stage width must be between 0 and 1.6.");
        }
        if (!double.IsFinite(stage.Crossfeed) || stage.Crossfeed is < 0.0 or > 0.6)
        {
            throw new ArgumentOutOfRangeException(nameof(stage), "Crossfeed must be between 0 and 0.6.");
        }
    }

    private static AudioState ParseState(JsonElement root)
    {
        var stageElement = root.GetProperty("stage");
        var bandsElement = root.GetProperty("peq");
        if (bandsElement.ValueKind != JsonValueKind.Array || bandsElement.GetArrayLength() != 15)
        {
            throw new InvalidDataException("CDC state must contain exactly 15 PEQ bands.");
        }

        var bands = new EqBand[15];
        var seen = new bool[15];
        foreach (var item in bandsElement.EnumerateArray())
        {
            var band = new EqBand(
                item.GetProperty("b").GetInt32(),
                item.GetProperty("t").GetInt32(),
                item.GetProperty("f").GetDouble(),
                item.GetProperty("g").GetDouble(),
                item.GetProperty("q").GetDouble(),
                item.GetProperty("en").GetBoolean());
            if (band.Index is < 0 or >= 15 || seen[band.Index])
            {
                throw new InvalidDataException("CDC state contains an invalid or duplicate PEQ band index.");
            }
            seen[band.Index] = true;
            bands[band.Index] = band;
        }

        return new AudioState(
            root.GetProperty("sr").GetInt32(),
            root.GetProperty("bits").GetInt32(),
            root.GetProperty("streaming").GetBoolean(),
            root.GetProperty("vol_db").GetDouble(),
            root.GetProperty("mute").GetInt32() != 0,
            root.GetProperty("preset").GetInt32(),
            root.GetProperty("preset_name").GetString() ?? string.Empty,
            root.GetProperty("preamp").GetDouble(),
            new StageSettings(
                stageElement.GetProperty("en").GetBoolean(),
                stageElement.GetProperty("width").GetDouble(),
                stageElement.GetProperty("crossfeed").GetDouble()),
            bands);
    }

    private static PresetListResponse ParsePresetList(JsonElement root)
    {
        var presetsElement = root.GetProperty("presets");
        if (presetsElement.ValueKind != JsonValueKind.Array)
        {
            throw new InvalidDataException("CDC preset list must be an array.");
        }

        var presets = presetsElement.EnumerateArray()
            .Select(item => new PresetInfo(
                item.GetProperty("id").GetInt32(),
                item.GetProperty("name").GetString() ?? string.Empty))
            .ToArray();
        return new PresetListResponse(root.GetProperty("active").GetInt32(), presets);
    }

    private static void ValidatePresetId(int id)
    {
        if (id is < 0 or >= 10)
        {
            throw new ArgumentOutOfRangeException(nameof(id), "Preset ID must be between 0 and 9.");
        }
    }

    private static string WriteRequest(Action<Utf8JsonWriter> write)
    {
        using var stream = new MemoryStream();
        using (var writer = new Utf8JsonWriter(stream))
        {
            writer.WriteStartObject();
            write(writer);
            writer.WriteEndObject();
        }
        return Encoding.UTF8.GetString(stream.ToArray());
    }
}
