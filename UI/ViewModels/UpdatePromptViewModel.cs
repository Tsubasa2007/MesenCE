using Avalonia.Threading;
using Mesen.Config;
using Mesen.Interop;
using Mesen.Utilities;
using Mesen.Windows;
using CommunityToolkit.Mvvm.ComponentModel;
using System;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net.Http;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;
using System.Threading.Tasks;

namespace Mesen.ViewModels
{
	public partial class UpdatePromptViewModel : ViewModelBase
	{
		//This fork's builds (the learning machines and the rest of its changes) are released on its own
		//GitHub page as dated builds - tags bbk-YYYY-MM-DD, a zip holding Mesen.exe for Windows x64 - so the
		//check reads that page. Upstream MesenCE's update file would offer its own builds, and taking one
		//would replace this one with a Mesen that has none of the fork's machines.
		private const string ReleaseApi = "https://api.github.com/repos/Tsubasa2007/MesenCE/releases/latest";
		private const string DownloadPrefix = "https://github.com/Tsubasa2007/MesenCE/releases/download/";

		public string LatestVersion { get; }
		public string InstalledVersion { get; }
		public bool IsNewer { get; }
		public string Changelog { get; }

		[ObservableProperty] public partial bool IsUpdating { get; internal set; }
		[ObservableProperty] public partial int Progress { get; internal set; }
		public UpdateFileInfo? FileInfo => _fileInfo;

		private UpdateFileInfo? _fileInfo;

		public UpdatePromptViewModel(string release, DateTime buildDate, bool isNewer, string notes, UpdateFileInfo? file)
		{
			LatestVersion = release;
			InstalledVersion = EmuApi.GetMesenVersion().ToString(3) + ", built " + buildDate.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture);
			IsNewer = isNewer;
			Changelog = notes;

			_fileInfo = file;
		}

		//The core's __DATE__ ("Dec  7 2026, 13:31:00")
		private static DateTime? GetBuildDate()
		{
			string date = EmuApi.GetMesenBuildDate().Split(',')[0];
			date = string.Join(" ", date.Split(' ', StringSplitOptions.RemoveEmptyEntries));
			return DateTime.TryParseExact(date, "MMM d yyyy", CultureInfo.InvariantCulture, DateTimeStyles.None, out DateTime d) ? d : null;
		}

		//The date in a tag like bbk-2026-11-02, else when the release was published
		private static DateTime? GetReleaseDate(string tag, JsonElement release)
		{
			Match m = Regex.Match(tag, @"(\d{4})-(\d{2})-(\d{2})");
			if(m.Success && DateTime.TryParseExact(m.Value, "yyyy-MM-dd", CultureInfo.InvariantCulture, DateTimeStyles.None, out DateTime d)) {
				return d;
			}
			if(release.TryGetProperty("published_at", out JsonElement published) && published.TryGetDateTime(out DateTime p)) {
				return p.Date;
			}
			return null;
		}

		public static async Task<UpdatePromptViewModel?> GetUpdateInformation(bool silent)
		{
			//A build made outside the project's CI carries no commit file, and its build date only says when its
			//core was last compiled, not what it holds - so for it only a check asked for from the menu runs
			if(silent && UpdateHelper.GetCommitHash() == null) {
				return null;
			}

			try {
				using(var client = new HttpClient()) {
					client.DefaultRequestHeaders.UserAgent.ParseAdd("MesenCE-update-check");
					client.DefaultRequestHeaders.Accept.ParseAdd("application/vnd.github+json");
					string data = await client.GetStringAsync(ReleaseApi);
					using JsonDocument doc = JsonDocument.Parse(data);
					JsonElement release = doc.RootElement;

					string tag = release.GetProperty("tag_name").GetString() ?? "";
					string notes = release.TryGetProperty("body", out JsonElement body) ? body.GetString() ?? "" : "";
					DateTime? releaseDate = GetReleaseDate(tag, release);
					DateTime? buildDate = GetBuildDate();
					if(releaseDate == null || buildDate == null) {
						return null;
					}

					//The Windows x64 zip (not the -vcd- one some releases carry too), checked against the SHA-256
					//GitHub keeps for it; the releases have no build for other systems
					UpdateFileInfo? file = null;
					if(OperatingSystem.IsWindows() && RuntimeInformation.OSArchitecture == Architecture.X64 && release.TryGetProperty("assets", out JsonElement assets)) {
						foreach(JsonElement asset in assets.EnumerateArray()) {
							string name = asset.TryGetProperty("name", out JsonElement n) ? n.GetString() ?? "" : "";
							string url = asset.TryGetProperty("browser_download_url", out JsonElement u) ? u.GetString() ?? "" : "";
							string digest = asset.TryGetProperty("digest", out JsonElement h) ? h.GetString() ?? "" : "";
							if(name.EndsWith("-win-x64.zip") && !name.Contains("-vcd-") && url.StartsWith(DownloadPrefix) && digest.StartsWith("sha256:")) {
								file = new UpdateFileInfo() { Platform = new[] { "win-x64" }, DownloadUrl = url, Hash = digest.Substring(7).ToUpperInvariant() };
								break;
							}
						}
					}

					return new UpdatePromptViewModel(tag, buildDate.Value, releaseDate.Value.Date > buildDate.Value.Date, notes, file);
				}
			} catch(Exception ex) {
				if(!silent) {
					Dispatcher.UIThread.Post(() => {
						MesenMsgBox.ShowException(ex);
					});
				}
			}

			return null;
		}

		public async Task<bool> UpdateMesen(UpdatePromptWindow wnd)
		{
			if(_fileInfo == null) {
				return false;
			}

			string downloadPath = Path.Combine(ConfigManager.BackupFolder, "Mesen." + LatestVersion);

			using(var client = new HttpClient()) {
				HttpResponseMessage response = await client.GetAsync(_fileInfo.DownloadUrl, HttpCompletionOption.ResponseHeadersRead);
				response.EnsureSuccessStatusCode();

				using Stream contentStream = await response.Content.ReadAsStreamAsync();
				using MemoryStream memoryStream = new MemoryStream();
				long? length = response.Content.Headers.ContentLength;
				if(length == null || length == 0) {
					return false;
				}

				byte[] buffer = new byte[0x10000];
				while(true) {
					int byteCount = await contentStream.ReadAsync(buffer, 0, buffer.Length);
					if(byteCount == 0) {
						break;
					} else {
						await memoryStream.WriteAsync(buffer, 0, byteCount);
						Dispatcher.UIThread.Post(() => {
							Progress = (int)((double)memoryStream.Length / length * 100);
						});
					}
				}

				using SHA256 sha256 = SHA256.Create();
				memoryStream.Position = 0;
				string hash = BitConverter.ToString(sha256.ComputeHash(memoryStream)).Replace("-", "");
				if(hash == _fileInfo.Hash) {
					using ZipArchive archive = new ZipArchive(memoryStream);
					foreach(var entry in archive.Entries) {
						downloadPath += Path.GetExtension(entry.Name);
						entry.ExtractToFile(downloadPath, true);
						break;
					}
				} else {
					File.Delete(downloadPath);
					Dispatcher.UIThread.Post(() => {
						MesenMsgBox.Show(wnd, "AutoUpdateInvalidFile", MessageBoxButtons.OK, MessageBoxIcon.Info, _fileInfo.Hash, hash);
					});
					return false;
				}
			}

			return UpdateHelper.LaunchUpdate(downloadPath);
		}
	}

	public class UpdateFileInfo
	{
		public string[] Platform { get; set; } = Array.Empty<string>();
		public string DownloadUrl { get; set; } = "";
		public string Hash { get; set; } = "";
	}

	public class UpdateInfo
	{
		public Version LatestVersion { get; set; } = new();
		public string ReleaseNotes { get; set; } = "";
		public UpdateFileInfo[] Files { get; set; } = Array.Empty<UpdateFileInfo>();
	}
}
