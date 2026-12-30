using System;
using System.Drawing;
using System.IO;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace LPStudio
{
    public partial class PreviewUserControl : UserControl
    {
        private MotionCompilerController motionCompilerController;
        private readonly OpenFileDialog openPngDialog = new OpenFileDialog();
        private readonly SaveFileDialog saveGcodeDialog = new SaveFileDialog();

        public PreviewUserControl()
        {
            InitializeComponent();
            motionCompilerController = new MotionCompilerController();

            openPngDialog.Filter =
                "PNG images (*.png)|*.png|" +
                "All images (*.png;*.jpg;*.jpeg;*.bmp)|*.png;*.jpg;*.jpeg;*.bmp|" +
                "All files (*.*)|*.*";
            openPngDialog.FilterIndex = 1;
            openPngDialog.RestoreDirectory = true;

            saveGcodeDialog.Filter = "G-code files (*.gcode)|*.gcode|All files (*.*)|*.*";
            saveGcodeDialog.FilterIndex = 1;
            saveGcodeDialog.RestoreDirectory = true;
            saveGcodeDialog.DefaultExt = "gcode";
            saveGcodeDialog.FileName = "output.gcode";
        }

        private void buttonBrowseInput_Click(object sender, EventArgs e)
        {
            if (openPngDialog.ShowDialog() == DialogResult.OK)
                textBoxInputPath.Text = openPngDialog.FileName;
        }

        private void buttonBrowseOutput_Click(object sender, EventArgs e)
        {
            string current = textBoxOutputPath.Text?.Trim();
            if (!string.IsNullOrEmpty(current))
            {
                string dir = Path.GetDirectoryName(current);
                if (!string.IsNullOrEmpty(dir) && Directory.Exists(dir))
                    saveGcodeDialog.InitialDirectory = dir;
            }

            if (saveGcodeDialog.ShowDialog() == DialogResult.OK)
                textBoxOutputPath.Text = saveGcodeDialog.FileName;
        }

        private async void buttonGenerate_Click(object sender, EventArgs e)
        {
            string input = textBoxInputPath.Text?.Trim();
            string output = textBoxOutputPath.Text?.Trim();

            if (string.IsNullOrEmpty(input) || !File.Exists(input))
            {
                MessageBox.Show("Please select a valid input PNG file.",
                    "Input required", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            if (string.IsNullOrEmpty(output))
            {
                MessageBox.Show("Please specify an output G-code path.",
                    "Output required", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            buttonGenerate.Enabled = false;
            buttonGenerate.Text = "Generating...";

            try
            {
                bool ok = await Task.Run(() =>
                    motionCompilerController.GenerateGCode(input, output));

                if (ok)
                {
                    // MotionCompiler writes preview.png to its CWD.
                    // In WinForms that is the app base directory.
                    string previewPath = Path.Combine(AppContext.BaseDirectory, "preview.png");
                    LoadImageIntoPictureBox(pictureBoxPreview, previewPath);

                    if (pictureBoxPreview.Image == null)
                        MessageBox.Show(
                            "G-code generated, but preview.png was not found.\n" +
                            "Check that generatePreview is enabled in the config.",
                            "Preview not available",
                            MessageBoxButtons.OK, MessageBoxIcon.Information);
                }
                else
                {
                    MessageBox.Show("Failed to generate G-code.",
                        "Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show($"Error: {ex.Message}",
                    "Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            finally
            {
                buttonGenerate.Enabled = true;
                buttonGenerate.Text = "Generate";
            }
        }

        private static void LoadImageIntoPictureBox(PictureBox box, string path)
        {
            if (string.IsNullOrEmpty(path) || !File.Exists(path))
            {
                box.Image?.Dispose();
                box.Image = null;
                return;
            }

            try
            {
                using (var fs = new FileStream(path, FileMode.Open, FileAccess.Read))
                using (var temp = Image.FromStream(fs))
                {
                    var copy = new Bitmap(temp);
                    box.Image?.Dispose();
                    box.Image = copy;
                }
            }
            catch (Exception ex)
            {
                box.Image?.Dispose();
                box.Image = null;
                MessageBox.Show($"Failed to load preview image:\n{ex.Message}",
                    "Preview Load Error", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            }
        }
    }
}
