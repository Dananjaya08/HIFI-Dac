using System.Collections.ObjectModel;
using System.ComponentModel;
using System.ComponentModel.DataAnnotations;
using System.IO;
using System.Management;
using System.Windows;
using System.Windows.Threading;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using HifiDac.App.ViewModels;
using HifiDac.Control.Protocol;
using HifiDac.Control.Transport;

namespace HifiDac.App.ViewModels;

public partial class MainViewModel : ObservableValidator, IAsyncDisposable
{
    private readonly CdcSerialClient _client = new();
    private readonly Dispatcher _dispatcher = Application.Current.Dispatcher;
    private bool _applyingDeviceState;

    public MainViewModel()
    {
        BandTypes =
        [
            new BandTypeChoice(0, "Peaking"),
            new BandTypeChoice(1, "Low Shelf"),
            new BandTypeChoice(2, "High Shelf"),
            new BandTypeChoice(3, "Low Pass"),
            new BandTypeChoice(4, "High Pass")
        ];
        Bands = new ObservableCollection<BandViewModel>(
            Enumerable.Range(0, 15).Select(CreateDefaultBand));
        foreach (var band in Bands)
        {
            SubscribeToBand(band);
        }

        _client.ConnectionChanged += OnConnectionChanged;
        _client.BackgroundCommandFailed += OnBackgroundCommandFailed;
        RefreshPorts();
    }

    public IReadOnlyList<BandTypeChoice> BandTypes { get; }

    public ObservableCollection<BandViewModel> Bands { get; }

    [ObservableProperty]
    private IReadOnlyList<PortChoice> ports = [];

    [ObservableProperty]
    private PortChoice? selectedPort;

    [ObservableProperty]
    private bool isConnected;

    [ObservableProperty]
    private bool hasDeviceState;

    public bool CanEditState => IsConnected && HasDeviceState;

    [ObservableProperty]
    private string statusMessage = "Terputus. Pilih port CDC lalu hubungkan.";

    [ObservableProperty]
    private string sampleRateText = "Belum diketahui";

    [ObservableProperty]
    [NotifyDataErrorInfo]
    [Range(-18.0, 6.0)]
    private double preampDb;

    [ObservableProperty]
    private bool stageEnabled;

    [ObservableProperty]
    [NotifyDataErrorInfo]
    [Range(0.0, 1.6)]
    private double stageWidth = 1.0;

    [ObservableProperty]
    [NotifyDataErrorInfo]
    [Range(0.0, 0.6)]
    private double stageCrossfeed;

    public string ConnectButtonText => IsConnected ? "Terhubung" : HasDeviceState ? "Hubungkan ulang" : "Hubungkan";

    [RelayCommand]
    private void RefreshPorts()
    {
        try
        {
            var detected = SerialPortCatalog.FindCdcPorts()
                .ToDictionary(port => port.PortName, StringComparer.OrdinalIgnoreCase);
            var choices = SerialPortCatalog.GetManualPortNames()
                .Select(portName => detected.TryGetValue(portName, out var port)
                    ? new PortChoice(portName, $"DAC CDC terdeteksi — {portName}")
                    : new PortChoice(portName, $"Manual — {portName}"))
                .OrderByDescending(port => detected.ContainsKey(port.PortName))
                .ThenBy(port => port.PortName, StringComparer.OrdinalIgnoreCase)
                .ToArray();

            Ports = choices;
            if (SelectedPort is null || choices.All(port => port.PortName != SelectedPort.PortName))
            {
                SelectedPort = choices.FirstOrDefault(port => detected.ContainsKey(port.PortName))
                               ?? choices.FirstOrDefault();
            }
            StatusMessage = choices.Length == 0
                ? "Tidak ada port serial. Hubungkan DAC lalu segarkan daftar."
                : IsConnected ? "Terhubung." : "Pilih port CDC lalu hubungkan.";
        }
        catch (ManagementException exception)
        {
            StatusMessage = $"Deteksi otomatis gagal: {exception.Message}";
        }
        catch (PlatformNotSupportedException exception)
        {
            StatusMessage = $"WMI tidak tersedia: {exception.Message}";
        }
    }

    [RelayCommand]
    private async Task ConnectAsync()
    {
        if (SelectedPort is null)
        {
            StatusMessage = "Pilih port serial terlebih dahulu.";
            return;
        }

        StatusMessage = $"Menghubungkan ke {SelectedPort.PortName}...";
        try
        {
            await _client.ConnectAsync(SelectedPort.PortName);
            var response = await _client.SendRequestAsync(CdcProtocol.GetStateRequest);
            if (response is not StateResponse stateResponse)
            {
                throw new InvalidDataException("Perangkat tidak mengembalikan state lengkap.");
            }

            ApplyDeviceState(stateResponse.State);
            StatusMessage = $"Terhubung ke {SelectedPort.PortName}.";
        }
        catch (Exception exception) when (
            exception is IOException or UnauthorizedAccessException or TimeoutException or
                InvalidOperationException or CdcProtocolException or InvalidDataException)
        {
            StatusMessage = $"Gagal terhubung: {exception.Message}";
        }
    }

    [RelayCommand]
    private async Task DisconnectAsync()
    {
        await _client.DisconnectAsync();
        StatusMessage = "Terputus. Hubungkan ulang saat perangkat tersedia.";
    }

    public async Task LoadPresetAsync(int presetId, CancellationToken cancellationToken = default)
    {
        var response = await _client.SendRequestAsync(
            CdcProtocol.LoadPresetRequest(presetId),
            cancellationToken);
        if (response is not StateResponse stateResponse)
        {
            throw new InvalidDataException("Perangkat tidak mengembalikan state setelah memuat preset.");
        }

        ApplyDeviceState(stateResponse.State);
        StatusMessage = $"Preset {presetId} dimuat.";
    }

    partial void OnPreampDbChanged(double value)
    {
        if (_applyingDeviceState || !IsConnected || !HasDeviceState || HasErrorsFor(nameof(PreampDb)))
        {
            return;
        }

        try
        {
            _client.QueueUpdate(new PreampUpdate(value));
        }
        catch (ArgumentOutOfRangeException exception)
        {
            StatusMessage = exception.Message;
        }
    }

    partial void OnStageEnabledChanged(bool value) => QueueStageUpdate();
    partial void OnStageWidthChanged(double value) => QueueStageUpdate();
    partial void OnStageCrossfeedChanged(double value) => QueueStageUpdate();

    partial void OnIsConnectedChanged(bool value)
    {
        OnPropertyChanged(nameof(ConnectButtonText));
        OnPropertyChanged(nameof(CanEditState));
    }

    partial void OnHasDeviceStateChanged(bool value)
    {
        OnPropertyChanged(nameof(ConnectButtonText));
        OnPropertyChanged(nameof(CanEditState));
    }

    public ValueTask DisposeAsync() => _client.DisposeAsync();

    private static BandViewModel CreateDefaultBand(int index) => new(index);

    private void SubscribeToBand(BandViewModel band)
    {
        band.PropertyChanged += (_, args) =>
        {
            if (_applyingDeviceState || !IsConnected || !HasDeviceState || band.HasErrors ||
                args.PropertyName is not (nameof(BandViewModel.Type) or nameof(BandViewModel.Enabled) or
                    nameof(BandViewModel.FrequencyHz) or nameof(BandViewModel.GainDb) or nameof(BandViewModel.Q)))
            {
                return;
            }

            try
            {
                _client.QueueUpdate(new BandUpdate(band.ToBand()));
            }
            catch (ArgumentOutOfRangeException exception)
            {
                StatusMessage = exception.Message;
            }
        };
    }

    private void QueueStageUpdate()
    {
        if (_applyingDeviceState || !IsConnected || !HasDeviceState ||
            HasErrorsFor(nameof(StageWidth)) || HasErrorsFor(nameof(StageCrossfeed)))
        {
            return;
        }

        try
        {
            _client.QueueUpdate(new StageUpdate(
                new StageSettings(StageEnabled, StageWidth, StageCrossfeed)));
        }
        catch (ArgumentOutOfRangeException exception)
        {
            StatusMessage = exception.Message;
        }
    }

    private void ApplyDeviceState(AudioState state)
    {
        _client.SeedUpdates(state);
        _applyingDeviceState = true;
        try
        {
            HasDeviceState = false;
            SampleRateText = $"{state.SampleRate:N0} Hz";
            PreampDb = state.PreampDb;
            StageEnabled = state.Stage.Enabled;
            StageWidth = state.Stage.Width;
            StageCrossfeed = state.Stage.Crossfeed;
            foreach (var band in Bands)
            {
                band.Apply(state.Bands[band.Index]);
            }
            HasDeviceState = true;
        }
        finally
        {
            _applyingDeviceState = false;
        }
    }

    private bool HasErrorsFor(string propertyName) => GetErrors(propertyName).Any();

    private void OnConnectionChanged(bool connected) =>
        _dispatcher.BeginInvoke(() =>
        {
            IsConnected = connected;
            if (!connected)
            {
                StatusMessage = "Terputus. Periksa kabel/port, lalu hubungkan ulang.";
            }
        });

    private void OnBackgroundCommandFailed(Exception exception) =>
        _dispatcher.BeginInvoke(() =>
        {
            StatusMessage = IsConnected
                ? $"Perintah gagal: {exception.Message}"
                : $"Koneksi terputus: {exception.Message} Hubungkan ulang.";
        });
}
