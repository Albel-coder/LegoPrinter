using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Data;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Net.NetworkInformation;
using System.Text;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace LPStudio
{
    public partial class PrepareUserControl : UserControl
    {
        private MotionCompilerController motionCompilerController;
        public PrepareUserControl()
        {
            InitializeComponent();

            string dllPath = Path.Combine(
            AppContext.BaseDirectory,
                "MotionCompiler.dll");

            Console.WriteLine($"DLL: {dllPath}\n" +
                $"Exists: {File.Exists(dllPath)}");

            motionCompilerController = new MotionCompilerController();
        }

        private void generate_Click(object sender, EventArgs e)
        {
            motionCompilerController.GenerateGCode("RustIsTheBest.png", "test.gcode");
        }
    }
}
