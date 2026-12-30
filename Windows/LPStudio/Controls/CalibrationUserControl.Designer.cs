namespace LPStudio
{
    partial class CalibrationUserControl
    {
        private System.ComponentModel.IContainer components = null;

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                if (components != null) components.Dispose();

                if (printerController != null && ownsController)
                {
                    try { printerController.Dispose(); }
                    catch { /* best effort */ }
                }
            }
            base.Dispose(disposing);
        }

        #region Component Designer generated code

        private void InitializeComponent()
        {
            this.tableLayoutPanel = new System.Windows.Forms.TableLayoutPanel();
            this.tableLayoutPanelMainMenu = new System.Windows.Forms.TableLayoutPanel();
            this.panelPrinter = new System.Windows.Forms.Panel();
            this.panelPrinterHead = new System.Windows.Forms.Panel();
            this.labelPrinterHead = new System.Windows.Forms.Label();
            this.textBoxConfigPath = new System.Windows.Forms.TextBox();
            this.buttonBrowse = new System.Windows.Forms.Button();
            this.buttonOpenInEditor = new System.Windows.Forms.Button();
            this.buttonLoadConfig = new System.Windows.Forms.Button();
            this.openFileDialog = new System.Windows.Forms.OpenFileDialog();
            this.tableLayoutPanel.SuspendLayout();
            this.tableLayoutPanelMainMenu.SuspendLayout();
            this.panelPrinter.SuspendLayout();
            this.panelPrinterHead.SuspendLayout();
            this.SuspendLayout();
            // 
            // tableLayoutPanel
            // 
            this.tableLayoutPanel.ColumnCount = 2;
            this.tableLayoutPanel.ColumnStyles.Add(new System.Windows.Forms.ColumnStyle(System.Windows.Forms.SizeType.Percent, 21.12403F));
            this.tableLayoutPanel.ColumnStyles.Add(new System.Windows.Forms.ColumnStyle(System.Windows.Forms.SizeType.Percent, 78.87597F));
            this.tableLayoutPanel.Controls.Add(this.tableLayoutPanelMainMenu, 0, 0);
            this.tableLayoutPanel.Dock = System.Windows.Forms.DockStyle.Fill;
            this.tableLayoutPanel.Location = new System.Drawing.Point(0, 0);
            this.tableLayoutPanel.Name = "tableLayoutPanel";
            this.tableLayoutPanel.RowCount = 1;
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Percent, 50F));
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Percent, 50F));
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Absolute, 257F));
            this.tableLayoutPanel.Size = new System.Drawing.Size(1032, 724);
            this.tableLayoutPanel.TabIndex = 0;
            // 
            // tableLayoutPanelMainMenu
            // 
            this.tableLayoutPanelMainMenu.ColumnCount = 1;
            this.tableLayoutPanelMainMenu.ColumnStyles.Add(new System.Windows.Forms.ColumnStyle(System.Windows.Forms.SizeType.Percent, 50F));
            this.tableLayoutPanelMainMenu.ColumnStyles.Add(new System.Windows.Forms.ColumnStyle(System.Windows.Forms.SizeType.Percent, 50F));
            this.tableLayoutPanelMainMenu.Controls.Add(this.panelPrinter, 0, 0);
            this.tableLayoutPanelMainMenu.Dock = System.Windows.Forms.DockStyle.Fill;
            this.tableLayoutPanelMainMenu.Location = new System.Drawing.Point(3, 3);
            this.tableLayoutPanelMainMenu.Name = "tableLayoutPanelMainMenu";
            this.tableLayoutPanelMainMenu.RowCount = 2;
            this.tableLayoutPanelMainMenu.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Percent, 82.7298F));
            this.tableLayoutPanelMainMenu.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Percent, 17.2702F));
            this.tableLayoutPanelMainMenu.Size = new System.Drawing.Size(211, 718);
            this.tableLayoutPanelMainMenu.TabIndex = 0;
            // 
            // panelPrinter
            // 
            this.panelPrinter.BackColor = System.Drawing.Color.FromArgb(((int)(((byte)(38)))), ((int)(((byte)(38)))), ((int)(((byte)(41)))));
            this.panelPrinter.Controls.Add(this.textBoxConfigPath);
            this.panelPrinter.Controls.Add(this.buttonBrowse);
            this.panelPrinter.Controls.Add(this.buttonLoadConfig);
            this.panelPrinter.Controls.Add(this.buttonOpenInEditor);
            this.panelPrinter.Controls.Add(this.panelPrinterHead);
            this.panelPrinter.Dock = System.Windows.Forms.DockStyle.Top;
            this.panelPrinter.Location = new System.Drawing.Point(3, 3);
            this.panelPrinter.Name = "panelPrinter";
            this.panelPrinter.Size = new System.Drawing.Size(205, 227);
            this.panelPrinter.TabIndex = 0;
            // 
            // panelPrinterHead
            // 
            this.panelPrinterHead.BackColor = System.Drawing.Color.FromArgb(((int)(((byte)(51)))), ((int)(((byte)(51)))), ((int)(((byte)(55)))));
            this.panelPrinterHead.Controls.Add(this.labelPrinterHead);
            this.panelPrinterHead.Dock = System.Windows.Forms.DockStyle.Top;
            this.panelPrinterHead.Location = new System.Drawing.Point(0, 0);
            this.panelPrinterHead.Name = "panelPrinterHead";
            this.panelPrinterHead.Size = new System.Drawing.Size(205, 43);
            this.panelPrinterHead.TabIndex = 0;
            // 
            // labelPrinterHead
            // 
            this.labelPrinterHead.ForeColor = System.Drawing.SystemColors.Info;
            this.labelPrinterHead.Location = new System.Drawing.Point(3, 0);
            this.labelPrinterHead.Name = "labelPrinterHead";
            this.labelPrinterHead.Size = new System.Drawing.Size(108, 40);
            this.labelPrinterHead.TabIndex = 0;
            this.labelPrinterHead.Text = "Printer";
            this.labelPrinterHead.TextAlign = System.Drawing.ContentAlignment.MiddleCenter;
            // 
            // textBoxConfigPath
            // 
            this.textBoxConfigPath.BackColor = System.Drawing.Color.FromArgb(((int)(((byte)(38)))), ((int)(((byte)(38)))), ((int)(((byte)(41)))));
            this.textBoxConfigPath.ForeColor = System.Drawing.Color.FromArgb(((int)(((byte)(150)))), ((int)(((byte)(150)))), ((int)(((byte)(150)))));
            this.textBoxConfigPath.Location = new System.Drawing.Point(32, 55);
            this.textBoxConfigPath.Name = "textBoxConfigPath";
            this.textBoxConfigPath.Size = new System.Drawing.Size(145, 22);
            this.textBoxConfigPath.TabIndex = 1;
            // 
            // buttonBrowse
            // 
            this.buttonBrowse.BackColor = System.Drawing.Color.FromArgb(((int)(((byte)(51)))), ((int)(((byte)(51)))), ((int)(((byte)(55)))));
            this.buttonBrowse.FlatAppearance.BorderSize = 0;
            this.buttonBrowse.FlatStyle = System.Windows.Forms.FlatStyle.Flat;
            this.buttonBrowse.ForeColor = System.Drawing.Color.FromArgb(((int)(((byte)(212)))), ((int)(((byte)(212)))), ((int)(((byte)(212)))));
            this.buttonBrowse.Location = new System.Drawing.Point(32, 85);
            this.buttonBrowse.Name = "buttonBrowse";
            this.buttonBrowse.Size = new System.Drawing.Size(145, 25);
            this.buttonBrowse.TabIndex = 2;
            this.buttonBrowse.Text = "Browse...";
            this.buttonBrowse.UseVisualStyleBackColor = false;
            this.buttonBrowse.Click += new System.EventHandler(this.buttonBrowse_Click);
            // 
            // buttonLoadConfig
            // 
            this.buttonLoadConfig.BackColor = System.Drawing.Color.FromArgb(((int)(((byte)(51)))), ((int)(((byte)(51)))), ((int)(((byte)(55)))));
            this.buttonLoadConfig.FlatAppearance.BorderSize = 0;
            this.buttonLoadConfig.FlatStyle = System.Windows.Forms.FlatStyle.Flat;
            this.buttonLoadConfig.ForeColor = System.Drawing.Color.FromArgb(((int)(((byte)(212)))), ((int)(((byte)(212)))), ((int)(((byte)(212)))));
            this.buttonLoadConfig.Location = new System.Drawing.Point(32, 115);
            this.buttonLoadConfig.Name = "buttonLoadConfig";
            this.buttonLoadConfig.Size = new System.Drawing.Size(145, 25);
            this.buttonLoadConfig.TabIndex = 3;
            this.buttonLoadConfig.Text = "Load config";
            this.buttonLoadConfig.UseVisualStyleBackColor = false;
            this.buttonLoadConfig.Click += new System.EventHandler(this.buttonLoadConfig_Click);
            // 
            // buttonOpenInEditor
            // 
            this.buttonOpenInEditor.BackColor = System.Drawing.Color.FromArgb(((int)(((byte)(51)))), ((int)(((byte)(51)))), ((int)(((byte)(55)))));
            this.buttonOpenInEditor.FlatAppearance.BorderSize = 0;
            this.buttonOpenInEditor.FlatStyle = System.Windows.Forms.FlatStyle.Flat;
            this.buttonOpenInEditor.ForeColor = System.Drawing.Color.FromArgb(((int)(((byte)(212)))), ((int)(((byte)(212)))), ((int)(((byte)(212)))));
            this.buttonOpenInEditor.Location = new System.Drawing.Point(32, 145);
            this.buttonOpenInEditor.Name = "buttonOpenInEditor";
            this.buttonOpenInEditor.Size = new System.Drawing.Size(145, 25);
            this.buttonOpenInEditor.TabIndex = 4;
            this.buttonOpenInEditor.Text = "Open in Editor";
            this.buttonOpenInEditor.UseVisualStyleBackColor = false;
            this.buttonOpenInEditor.Click += new System.EventHandler(this.buttonOpenInEditor_Click);
            // 
            // openFileDialog
            // 
            this.openFileDialog.FileName = "openFileDialog";
            // 
            // CalibrationUserControl
            // 
            this.AutoScaleDimensions = new System.Drawing.SizeF(8F, 16F);
            this.AutoScaleMode = System.Windows.Forms.AutoScaleMode.Font;
            this.BackColor = System.Drawing.Color.FromArgb(((int)(((byte)(38)))), ((int)(((byte)(38)))), ((int)(((byte)(41)))));
            this.Controls.Add(this.tableLayoutPanel);
            this.Name = "CalibrationUserControl";
            this.Size = new System.Drawing.Size(1032, 724);
            this.tableLayoutPanel.ResumeLayout(false);
            this.tableLayoutPanelMainMenu.ResumeLayout(false);
            this.panelPrinter.ResumeLayout(false);
            this.panelPrinter.PerformLayout();
            this.panelPrinterHead.ResumeLayout(false);
            this.ResumeLayout(false);
        }

        #endregion

        private System.Windows.Forms.TableLayoutPanel tableLayoutPanel;
        private System.Windows.Forms.TableLayoutPanel tableLayoutPanelMainMenu;
        private System.Windows.Forms.Panel panelPrinter;
        private System.Windows.Forms.Panel panelPrinterHead;
        private System.Windows.Forms.Label labelPrinterHead;
        private System.Windows.Forms.TextBox textBoxConfigPath;
        private System.Windows.Forms.Button buttonBrowse;
        private System.Windows.Forms.Button buttonOpenInEditor;
        private System.Windows.Forms.Button buttonLoadConfig;
        private System.Windows.Forms.OpenFileDialog openFileDialog;
    }
}
