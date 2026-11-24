namespace LPStudio
{
    partial class PrepareUserControl
    {
        /// <summary> 
        /// Required constructor variable.
        /// </summary>
        private System.ComponentModel.IContainer components = null;

        /// <summary> 
        /// Release all used resources.
        /// </summary>
        /// <param name="disposing">true if the managed resource should be disposed; otherwise, false.</param>
        protected override void Dispose(bool disposing)
        {
            if (disposing && (components != null))
            {
                components.Dispose();
            }
            base.Dispose(disposing);
        }

        #region Код, автоматически созданный конструктором компонентов

        /// <summary> 
        /// Required method for constructor support - do not modify 
        /// the contents of this method using a code editor.
        /// </summary>
        private void InitializeComponent()
        {
            this.generate = new System.Windows.Forms.Button();
            this.SuspendLayout();
            // 
            // generate
            // 
            this.generate.Location = new System.Drawing.Point(42, 27);
            this.generate.Name = "generate";
            this.generate.Size = new System.Drawing.Size(106, 46);
            this.generate.TabIndex = 0;
            this.generate.Text = "generate";
            this.generate.UseVisualStyleBackColor = true;
            this.generate.Click += new System.EventHandler(this.generate_Click);
            // 
            // PrepareUserControl
            // 
            this.AutoScaleDimensions = new System.Drawing.SizeF(8F, 16F);
            this.AutoScaleMode = System.Windows.Forms.AutoScaleMode.Font;
            this.Controls.Add(this.generate);
            this.Name = "PrepareUserControl";
            this.Size = new System.Drawing.Size(669, 471);
            this.ResumeLayout(false);

        }

        #endregion

        private System.Windows.Forms.Button generate;
    }
}
