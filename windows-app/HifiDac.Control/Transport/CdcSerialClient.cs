using System.Diagnostics;
using System.IO;
using HifiDac.Control.Protocol;

namespace HifiDac.Control.Transport;

public sealed class CdcSerialClient : IAsyncDisposable
{
    private static readonly TimeSpan ResponseTimeout = TimeSpan.FromMilliseconds(500);
    private static readonly TimeSpan MinimumSendInterval = TimeSpan.FromMilliseconds(40);
    private readonly SemaphoreSlim _requestGate = new(1, 1);
    private readonly SemaphoreSlim _updateAvailable = new(0);
    private readonly object _coalescerLock = new();
    private readonly CdcUpdateCoalescer _coalescer = new();
    private SerialPortLineTransport? _transport;
    private CancellationTokenSource? _connectionLifetime;
    private Task? _updatePump;
    private long _lastSendTimestamp;

    public bool IsConnected => Volatile.Read(ref _transport) is not null;

    public event Action<bool>? ConnectionChanged;
    public event Action<Exception>? BackgroundCommandFailed;

    public async Task ConnectAsync(string portName, CancellationToken cancellationToken = default)
    {
        await DisconnectAsync(cancellationToken).ConfigureAwait(false);

        var transport = new SerialPortLineTransport(portName);
        try
        {
            await transport.OpenAsync(cancellationToken).ConfigureAwait(false);
        }
        catch
        {
            await transport.DisposeAsync().ConfigureAwait(false);
            throw;
        }

        var connectionLifetime = new CancellationTokenSource();
        _connectionLifetime = connectionLifetime;
        Volatile.Write(ref _transport, transport);
        _lastSendTimestamp = 0;
        _updatePump = Task.Run(() => RunUpdatePumpAsync(connectionLifetime.Token));
        ConnectionChanged?.Invoke(true);
    }

    public async Task DisconnectAsync(CancellationToken cancellationToken = default)
    {
        _connectionLifetime?.Cancel();
        await _requestGate.WaitAsync(cancellationToken).ConfigureAwait(false);
        var wasConnected = false;
        try
        {
            var transport = Interlocked.Exchange(ref _transport, null);
            if (transport is not null)
            {
                wasConnected = true;
                await transport.DisposeAsync().ConfigureAwait(false);
            }
        }
        finally
        {
            _requestGate.Release();
        }

        _connectionLifetime?.Dispose();
        _connectionLifetime = null;
        if (wasConnected)
        {
            ConnectionChanged?.Invoke(false);
        }
    }

    public async Task<CdcResponse> SendRequestAsync(string request, CancellationToken cancellationToken = default)
    {
        await _requestGate.WaitAsync(cancellationToken).ConfigureAwait(false);
        try
        {
            var transport = Volatile.Read(ref _transport)
                ?? throw new InvalidOperationException("The DAC CDC port is not connected.");
            using var linkedSource = CreateLinkedRequestLifetime(cancellationToken, _connectionLifetime);
            return await SendWithRetryAsync(transport, request, linkedSource.Token).ConfigureAwait(false);
        }
        finally
        {
            _requestGate.Release();
        }
    }

    internal static CancellationTokenSource CreateLinkedRequestLifetime(
        CancellationToken requestToken,
        CancellationTokenSource? connectionLifetime)
    {
        try
        {
            return CancellationTokenSource.CreateLinkedTokenSource(
                requestToken,
                connectionLifetime?.Token ?? CancellationToken.None);
        }
        catch (ObjectDisposedException exception)
        {
            throw new InvalidOperationException("Tidak terhubung ke perangkat CDC.", exception);
        }
    }

    public void SeedUpdates(AudioState state)
    {
        lock (_coalescerLock)
        {
            _coalescer.Seed(state);
        }
    }

    public void QueueUpdate(CdcUpdate update)
    {
        var queued = false;
        lock (_coalescerLock)
        {
            queued = _coalescer.Enqueue(update);
        }

        if (queued)
        {
            _updateAvailable.Release();
        }
    }

    public async ValueTask DisposeAsync()
    {
        await DisconnectAsync().ConfigureAwait(false);
        if (_updatePump is not null)
        {
            try
            {
                await _updatePump.ConfigureAwait(false);
            }
            catch (OperationCanceledException)
            {
            }
        }
        _requestGate.Dispose();
        _updateAvailable.Dispose();
    }

    private async Task RunUpdatePumpAsync(CancellationToken cancellationToken)
    {
        try
        {
            while (true)
            {
                await _updateAvailable.WaitAsync(cancellationToken).ConfigureAwait(false);
                await _requestGate.WaitAsync(cancellationToken).ConfigureAwait(false);
                try
                {
                    while (!cancellationToken.IsCancellationRequested)
                    {
                        CdcUpdate? update;
                        lock (_coalescerLock)
                        {
                            if (!_coalescer.TryDequeue(out update))
                            {
                                break;
                            }
                        }

                        var transport = Volatile.Read(ref _transport);
                        if (transport is null)
                        {
                            break;
                        }

                        try
                        {
                            await SendWithRetryAsync(transport, update!.ToRequest(), cancellationToken)
                                .ConfigureAwait(false);
                        }
                        catch (CdcProtocolException exception)
                        {
                            lock (_coalescerLock)
                            {
                                _coalescer.MarkFailed(update!);
                            }
                            BackgroundCommandFailed?.Invoke(exception);
                        }
                        catch (OperationCanceledException) when (cancellationToken.IsCancellationRequested)
                        {
                            break;
                        }
                        catch (Exception exception) when (
                            exception is TimeoutException or IOException or UnauthorizedAccessException)
                        {
                            await MarkDisconnectedAsync().ConfigureAwait(false);
                            BackgroundCommandFailed?.Invoke(exception);
                            break;
                        }
                    }
                }
                finally
                {
                    _requestGate.Release();
                }
            }
        }
        catch (OperationCanceledException) when (cancellationToken.IsCancellationRequested)
        {
        }
    }

    private async Task<CdcResponse> SendWithRetryAsync(
        SerialPortLineTransport transport,
        string request,
        CancellationToken cancellationToken)
    {
        for (var attempt = 0; attempt < 2; attempt++)
        {
            await WaitForSendSlotAsync(cancellationToken).ConfigureAwait(false);
            try
            {
                _lastSendTimestamp = Stopwatch.GetTimestamp();
                var responseLine = await transport.ExchangeAsync(request, ResponseTimeout, cancellationToken)
                    .ConfigureAwait(false);
                return CdcProtocol.ParseResponse(responseLine);
            }
            catch (TimeoutException) when (attempt == 0)
            {
            }
            catch (TimeoutException)
            {
                await MarkDisconnectedAsync().ConfigureAwait(false);
                throw;
            }
            catch (Exception exception) when (
                exception is IOException or UnauthorizedAccessException or ObjectDisposedException)
            {
                await MarkDisconnectedAsync().ConfigureAwait(false);
                throw new IOException("The CDC connection was lost while waiting for a response.", exception);
            }
        }

        throw new InvalidOperationException("The CDC retry loop ended unexpectedly.");
    }

    private async Task WaitForSendSlotAsync(CancellationToken cancellationToken)
    {
        if (_lastSendTimestamp == 0)
        {
            return;
        }

        var elapsed = Stopwatch.GetElapsedTime(_lastSendTimestamp);
        var remaining = MinimumSendInterval - elapsed;
        if (remaining > TimeSpan.Zero)
        {
            await Task.Delay(remaining, cancellationToken).ConfigureAwait(false);
        }
    }

    private async Task MarkDisconnectedAsync()
    {
        _connectionLifetime?.Cancel();
        var transport = Interlocked.Exchange(ref _transport, null);
        if (transport is not null)
        {
            await transport.DisposeAsync().ConfigureAwait(false);
            ConnectionChanged?.Invoke(false);
        }
    }
}
