using System;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

namespace LPStudio
{
    public partial class CalibrationUserControl : UserControl
    {
        private PrinterController printerController;
        private bool ownsController;

        public CalibrationUserControl() : this(null) { }

        public CalibrationUserControl(PrinterController controller)
        {
            InitializeComponent();

            if (controller != null)
            {
                printerController = controller;
                ownsController = false;
            }
            else
            {
                printerController = new PrinterController();
                ownsController = true;
            }

            textBoxConfigPath.Text = DefaultConfigPath();
        }

        private static string DefaultConfigPath()
            => Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "Printer.cfg");

        public void AttachController(PrinterController controller)
        {
            if (controller == null) return;

            if (printerController != null && printerController != controller && ownsController)
            {
                try { printerController.Dispose(); } catch { /* best effort */ }
            }

            printerController = controller;
            ownsController = false;
        }

        private void buttonBrowse_Click(object sender, EventArgs e)
        {
            openFileDialog.Filter = "Printer config (*.cfg)|*.cfg|All files (*.*)|*.*";
            openFileDialog.FilterIndex = 1;
            openFileDialog.RestoreDirectory = true;

            string current = textBoxConfigPath.Text;
            if (!string.IsNullOrEmpty(current))
            {
                string dir = Path.GetDirectoryName(current);
                if (!string.IsNullOrEmpty(dir) && Directory.Exists(dir))
                    openFileDialog.InitialDirectory = dir;
            }

            if (openFileDialog.ShowDialog() == DialogResult.OK)
                textBoxConfigPath.Text = openFileDialog.FileName;
        }

        private void buttonOpenInEditor_Click(object sender, EventArgs e)
        {
            string path = textBoxConfigPath?.Text?.Trim();
            if (string.IsNullOrEmpty(path)) { MessageBox.Show("Config file path is empty."); return; }

            if (!File.Exists(path))
            {
                var answer = MessageBox.Show(
                    $"Config file not found:\n{path}\n\nCreate default config file?",
                    "File not found", MessageBoxButtons.YesNo, MessageBoxIcon.Question);
                if (answer != DialogResult.Yes) return;

                if (!printerController.SaveConfig(path))
                {
                    MessageBox.Show("Failed to save default config.");
                    return;
                }
            }

            try
            {
                Process.Start(new ProcessStartInfo { FileName = path, UseShellExecute = true });
            }
            catch (Exception ex)
            {
                MessageBox.Show($"Failed to open file: {ex.Message}");
            }
        }

        private void buttonLoadConfig_Click(object sender, EventArgs e)
        {
            string path = textBoxConfigPath?.Text?.Trim();
            if (string.IsNullOrEmpty(path)) { MessageBox.Show("Config file path is empty."); return; }
            if (!File.Exists(path)) { MessageBox.Show($"Config file not found:\n{path}"); return; }

            bool ok = printerController.LoadConfig(path);
            MessageBox.Show(ok
                ? "Config loaded successfully."
                : "Failed to load config. Check for syntax errors (see device log).");
        }
    }
}
