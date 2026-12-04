using System.ComponentModel.DataAnnotations;
using CommunityToolkit.Mvvm.ComponentModel;
using HifiDac.Control.Protocol;

namespace HifiDac.App.ViewModels;

public partial class BandViewModel : ObservableValidator
{
    public BandViewModel(int index)
    {
        Index = index;
    }

    public int Index { get; }

    [ObservableProperty]
    [NotifyDataErrorInfo]
    [Range(0, 4)]
    private int type;

    [ObservableProperty]
    private bool enabled;

    [ObservableProperty]
    [NotifyDataErrorInfo]
    [Range(20.0, 20_000.0)]
    private double frequencyHz = 1_000.0;

    [ObservableProperty]
    [NotifyDataErrorInfo]
    [Range(-12.0, 12.0)]
    private double gainDb;

    [ObservableProperty]
    [NotifyDataErrorInfo]
    [Range(0.3, 10.0)]
    private double q = 1.0;

    public double FrequencySliderValue
    {
        get => Math.Clamp(
            (Math.Log10(FrequencyHz) - Math.Log10(20.0)) /
            (Math.Log10(20_000.0) - Math.Log10(20.0)) * 1_000.0,
            0.0,
            1_000.0);
        set
        {
            var bounded = Math.Clamp(value, 0.0, 1_000.0);
            FrequencyHz = Math.Pow(
                10.0,
                Math.Log10(20.0) +
                bounded / 1_000.0 * (Math.Log10(20_000.0) - Math.Log10(20.0)));
        }
    }

    public EqBand ToBand() => new(Index, Type, FrequencyHz, GainDb, Q, Enabled);

    public void Apply(EqBand band)
    {
        Type = band.Type;
        Enabled = band.Enabled;
        FrequencyHz = band.FrequencyHz;
        GainDb = band.GainDb;
        Q = band.Q;
        ValidateAllProperties();
    }

    partial void OnFrequencyHzChanged(double value) => OnPropertyChanged(nameof(FrequencySliderValue));
}
