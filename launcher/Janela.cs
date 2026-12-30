using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;

[assembly: AssemblyTitle("ARCSPOT Launcher")]
[assembly: AssemblyVersion("1.8.2.0")]

namespace Arcspot
{
    public class Janela : Form
    {
        static readonly Color Fundo = Color.FromArgb(17, 19, 24);
        static readonly Color Cartao = Color.FromArgb(28, 31, 38);
        static readonly Color Texto = Color.FromArgb(232, 234, 238);
        static readonly Color Fraco = Color.FromArgb(150, 156, 168);
        static readonly Color Destaque = Color.FromArgb(244, 208, 63);

        readonly Label caminho = new Label();
        readonly Label estado = new Label();
        readonly CheckBox camada = new CheckBox();
        readonly CheckBox escala = new CheckBox();
        readonly CheckBox motor = new CheckBox();
        readonly FlowLayoutPanel mods = new FlowLayoutPanel();
        readonly DataGridView tabela = new DataGridView();
        readonly Button jogar = new Button();
        readonly Button repetir = new Button();
        readonly Button analisar = new Button();
        Jogo jogo;
        bool preenchendo, repetindo, analisando;

        static string Versao
        {
            get { return Assembly.GetExecutingAssembly().GetName().Version.ToString(3); }
        }

        static string Nosso
        {
            get { return Path.Combine(AppDomain.CurrentDomain.BaseDirectory, Jogo.NomeDaCamada); }
        }

        static string Config
        {
            get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "ArcspotLauncher", "pasta.txt"); }
        }

        public Janela(string pasta)
        {
            Text = "ARCSPOT Launcher " + Versao;
            Font = new Font("Segoe UI", 10f);
            BackColor = Fundo;
            ForeColor = Texto;
            AutoScaleMode = AutoScaleMode.Dpi;
            AutoScaleDimensions = new SizeF(96f, 96f);
            ClientSize = new Size(860, 560);
            MinimumSize = new Size(780, 520);
            StartPosition = FormStartPosition.CenterScreen;

            var grade = new TableLayoutPanel { Dock = DockStyle.Fill, Padding = new Padding(24, 18, 24, 20), ColumnCount = 2, RowCount = 3 };
            grade.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 42));
            grade.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 58));
            grade.RowStyles.Add(new RowStyle(SizeType.Absolute, 92));
            grade.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            grade.RowStyles.Add(new RowStyle(SizeType.Absolute, 72));
            Controls.Add(grade);

            var topo = new Panel { Dock = DockStyle.Fill };
            topo.Controls.Add(new Label { Text = "ARCSPOT", Font = new Font("Segoe UI", 20f, FontStyle.Bold), ForeColor = Destaque, AutoSize = true, Location = new Point(-2, 0) });
            caminho.SetBounds(0, 48, 640, 24);
            caminho.ForeColor = Fraco;
            caminho.AutoEllipsis = true;
            caminho.Anchor = AnchorStyles.Left | AnchorStyles.Right | AnchorStyles.Top;
            topo.Controls.Add(caminho);
            var trocar = Botao("Trocar pasta", Cartao, Texto);
            trocar.Size = new Size(130, 34);
            trocar.Click += delegate { EscolherPasta(); };
            topo.Controls.Add(trocar);
            topo.Resize += delegate
            {
                trocar.Location = new Point(topo.Width - trocar.Width, 42);
                caminho.Width = Math.Max(50, trocar.Left - 16);
            };
            grade.Controls.Add(topo, 0, 0);
            grade.SetColumnSpan(topo, 2);

            mods.Dock = DockStyle.Fill;
            mods.FlowDirection = FlowDirection.TopDown;
            mods.WrapContents = false;
            mods.AutoScroll = true;
            mods.BackColor = Cartao;
            mods.Padding = new Padding(16, 12, 8, 8);
            mods.Margin = new Padding(0, 0, 12, 0);
            grade.Controls.Add(mods, 0, 1);

            PrepararTabela();
            var direita = new Panel { Dock = DockStyle.Fill, BackColor = Cartao, Padding = new Padding(16, 12, 16, 12), Margin = new Padding(0) };
            direita.Controls.Add(tabela);
            var rodape = new Panel { Dock = DockStyle.Bottom, Height = 70, Padding = new Padding(0, 8, 0, 0) };
            Pintar(repetir, "Repetir quadro", Color.FromArgb(48, 52, 62), Texto);
            repetir.Dock = DockStyle.Right;
            repetir.Width = 140;
            repetir.Click += delegate { Repetir(); };
            Pintar(analisar, "Analisar quadro", Color.FromArgb(48, 52, 62), Texto);
            analisar.Dock = DockStyle.Right;
            analisar.Width = 140;
            analisar.Click += delegate { Analisar(); };
            // O último a entrar fica mais perto da borda: a linha das teclas em cima, e embaixo os dois botões.
            rodape.Controls.Add(analisar);
            rodape.Controls.Add(new Panel { Dock = DockStyle.Right, Width = 8 });
            rodape.Controls.Add(repetir);
            rodape.Controls.Add(new Label { Text = "No jogo: F7 menu, F8 painel, F9 medição.", Dock = DockStyle.Top, Height = 28, ForeColor = Fraco });
            direita.Controls.Add(rodape);
            direita.Controls.Add(Titulo("Medições", DockStyle.Top));
            grade.Controls.Add(direita, 1, 1);

            var baixo = new Panel { Dock = DockStyle.Fill, Margin = new Padding(0, 14, 0, 0) };
            estado.Dock = DockStyle.Fill;
            estado.TextAlign = ContentAlignment.MiddleLeft;
            estado.ForeColor = Fraco;
            estado.Padding = new Padding(0, 0, 16, 0);
            baixo.Controls.Add(estado);
            var botao = jogar;
            Pintar(botao, "JOGAR", Destaque, Color.FromArgb(20, 20, 20));
            botao.Font = new Font("Segoe UI", 13f, FontStyle.Bold);
            botao.Dock = DockStyle.Right;
            botao.Width = 190;
            botao.Click += delegate { Jogar(); };
            baixo.Controls.Add(botao);
            grade.Controls.Add(baixo, 0, 2);
            grade.SetColumnSpan(baixo, 2);

            camada.CheckedChanged += delegate { if (!preenchendo) MudarCamada(); };
            escala.CheckedChanged += delegate { if (!preenchendo) MudarEscala(); };
            motor.CheckedChanged += delegate { if (!preenchendo) MudarMotor(); };
            // Ao voltar do jogo, só as medições mudam. Refazer a lista de mods aqui engoliria o clique
            // de quem volta para a janela clicando direto em um mod.
            Activated += delegate { MostrarMedicoes(); MostrarMotor(); };
            Abrir(pasta, false);
        }

        // ------------------------------------------------------------ aparência

        static Button Botao(string texto, Color fundo, Color letra)
        {
            var b = new Button();
            Pintar(b, texto, fundo, letra);
            return b;
        }

        static void Pintar(Button b, string texto, Color fundo, Color letra)
        {
            b.Text = texto;
            b.BackColor = fundo;
            b.ForeColor = letra;
            b.FlatStyle = FlatStyle.Flat;
            b.FlatAppearance.BorderSize = 0;
            b.Cursor = Cursors.Hand;
        }

        static Label Titulo(string texto, DockStyle dock)
        {
            return new Label { Text = texto, Dock = dock, Height = 32, Font = new Font("Segoe UI", 12f, FontStyle.Bold), ForeColor = Texto };
        }

        void PrepararTabela()
        {
            tabela.Dock = DockStyle.Fill;
            tabela.BackgroundColor = Cartao;
            tabela.BorderStyle = BorderStyle.None;
            tabela.GridColor = Color.FromArgb(48, 52, 62);
            tabela.CellBorderStyle = DataGridViewCellBorderStyle.SingleHorizontal;
            tabela.ColumnHeadersBorderStyle = DataGridViewHeaderBorderStyle.None;
            tabela.EnableHeadersVisualStyles = false;
            tabela.RowHeadersVisible = false;
            tabela.ReadOnly = true;
            tabela.AllowUserToAddRows = false;
            tabela.AllowUserToDeleteRows = false;
            tabela.AllowUserToResizeRows = false;
            tabela.MultiSelect = false;
            tabela.SelectionMode = DataGridViewSelectionMode.FullRowSelect;
            tabela.ColumnHeadersHeightSizeMode = DataGridViewColumnHeadersHeightSizeMode.DisableResizing;
            tabela.ColumnHeadersHeight = 30;
            tabela.RowTemplate.Height = 30;
            var celula = new DataGridViewCellStyle { Font = Font, BackColor = Cartao, ForeColor = Texto, SelectionBackColor = Color.FromArgb(44, 48, 58), SelectionForeColor = Texto };
            tabela.DefaultCellStyle = celula;
            tabela.ColumnHeadersDefaultCellStyle = new DataGridViewCellStyle(celula) { ForeColor = Fraco, SelectionBackColor = Cartao, SelectionForeColor = Fraco };
            Coluna("Quando", 100, false);
            Coluna("Mods", 120, true);
            Coluna("API", 84, false);
            Coluna("FPS", 54, false);
            Coluna("1% low", 62, false);
        }

        void Coluna(string nome, int largura, bool estica)
        {
            var c = new DataGridViewTextBoxColumn { HeaderText = nome, Width = largura, SortMode = DataGridViewColumnSortMode.NotSortable };
            if (estica) { c.AutoSizeMode = DataGridViewAutoSizeColumnMode.Fill; c.MinimumWidth = 80; }
            tabela.Columns.Add(c);
        }

        CheckBox Opcao(CheckBox c, string texto, bool ligado)
        {
            c.Text = texto;
            c.Checked = ligado;
            c.AutoSize = true;
            c.ForeColor = Texto;
            c.Margin = new Padding(0, 6, 0, 2);
            return c;
        }

        void Dizer(string texto, bool erro)
        {
            estado.Text = texto;
            estado.ForeColor = erro ? Color.FromArgb(240, 128, 120) : Fraco;
        }

        // ------------------------------------------------------------ ações

        void Abrir(string pasta, bool guardar)
        {
            try
            {
                jogo = new Jogo(pasta);
                caminho.Text = jogo.Pasta;
                if (guardar)
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(Config));
                    File.WriteAllText(Config, jogo.Pasta);
                }
                Dizer("Pronto.", false);
                AtualizarCamada();
            }
            catch (Aviso a)
            {
                if (jogo == null) caminho.Text = "GTA IV não encontrado";
                Dizer(string.IsNullOrEmpty(pasta) ? "Clique em \"Trocar pasta\" e mostre onde está o GTAIV.exe." : a.Message, true);
            }
            Atualizar();
        }

        void Atualizar()
        {
            preenchendo = true;
            mods.SuspendLayout();
            mods.Controls.Clear();
            mods.Controls.Add(Titulo("Camada gráfica", DockStyle.None));
            mods.Controls.Add(Opcao(camada, "Painel de FPS e efeitos", jogo != null && jogo.CamadaLigada));
            mods.Controls.Add(new Label { Text = jogo != null && jogo.CamadaLigada ? "Versão dentro do jogo: " + jogo.VersaoNoJogo : "Entra no jogo junto com o FusionFix", AutoSize = true, ForeColor = Fraco, Margin = new Padding(18, 0, 0, 6) });
            var comCamada = jogo != null && jogo.CamadaLigada;
            mods.Controls.Add(Opcao(escala, "Ampliar resolução menor para a tela", comCamada && jogo.EscalaLigada));
            escala.Enabled = comCamada;
            mods.Controls.Add(new Label { Text = "Só em tela cheia: escolha no jogo uma resolução menor, como 1600x900", AutoSize = false, Height = 34, ForeColor = Fraco, Margin = new Padding(18, 0, 0, 6) });
            mods.Controls.Add(Opcao(motor, "Motor próprio (experimental)", comCamada && jogo.MotorLigado));
            motor.Enabled = comCamada;
            mods.Controls.Add(new Label { Text = "Desenha o jogo sem o DXVK. Se falhar, ele se desliga e o jogo volta ao de sempre", AutoSize = false, Height = 34, ForeColor = Fraco, Margin = new Padding(18, 0, 0, 14) });
            mods.Controls.Add(Titulo("Mods", DockStyle.None));
            var lista = jogo == null ? new Mod[0] : jogo.Mods().ToArray();
            foreach (var m in lista)
            {
                var mod = m;
                var c = Opcao(new CheckBox(), mod.Nome, mod.Ligado);
                c.CheckedChanged += delegate { if (!preenchendo) MudarMod(mod, c); };
                mods.Controls.Add(c);
            }
            if (lista.Length == 0)
                mods.Controls.Add(new Label { Text = "Nenhum mod na pasta update.", AutoSize = true, ForeColor = Fraco, Margin = new Padding(0, 6, 0, 0) });
            foreach (Control c in mods.Controls) if (c is Label && !c.AutoSize) c.Width = 240;
            mods.ResumeLayout();
            mods.Enabled = jogo != null;
            jogar.Enabled = jogo != null;
            preenchendo = false;
            MostrarMedicoes();
        }

        void MostrarMedicoes()
        {
            tabela.Rows.Clear();
            if (jogo != null)
            {
                foreach (var m in jogo.Medicoes())
                    tabela.Rows.Add(m.Data.Length >= 16 ? m.Data.Substring(8, 2) + "/" + m.Data.Substring(5, 2) + " " + m.Data.Substring(11, 5) : m.Data,
                        m.Mods, m.Api, m.Fps.ToString("0.0"), m.UmPorcento.ToString("0.0"));
            }
            tabela.ClearSelection();
            var temQuadro = jogo != null && File.Exists(jogo.QuadroGravado);
            repetir.Enabled = temQuadro && !repetindo;
            analisar.Enabled = temQuadro && !analisando;
        }

        // Faz a ação só com o jogo fechado e mostra o erro em português se algo falhar.
        bool Tentar(Action acao, string certo)
        {
            try
            {
                if (Jogo.Rodando()) throw new Aviso("O GTA IV está aberto. Feche o jogo e tente de novo.");
                acao();
                Dizer(certo, false);
                return true;
            }
            catch (Aviso a) { Dizer(a.Message, true); }
            catch (UnauthorizedAccessException) { Dizer("O Windows não deixou mexer na pasta do jogo. Abra o launcher como administrador.", true); }
            catch (IOException e) { Dizer("Não deu certo: " + e.Message, true); }
            return false;
        }

        // Troca a cópia que está dentro do jogo se este launcher trouxe outra. Falso se não conseguiu.
        bool AtualizarCamada()
        {
            if (!jogo.CamadaDesatualizada(Nosso)) return true;
            return Tentar(delegate { jogo.LigarCamada(Nosso); }, "Camada atualizada para a versão " + Versao + ". Pode jogar.");
        }

        void MudarCamada()
        {
            var ligar = camada.Checked;
            Tentar(delegate { if (ligar) jogo.LigarCamada(Nosso); else jogo.DesligarCamada(); },
                ligar ? "Camada ligada. Ela entra na próxima vez que abrir o jogo." : "Camada desligada. O jogo voltou ao normal.");
            BeginInvoke(new Action(Atualizar));
        }

        // A camada desliga esta opção sozinha se o motor falhar: ao voltar do jogo, mostra como ela ficou.
        void MostrarMotor()
        {
            if (jogo == null || !jogo.CamadaLigada || motor.Checked == jogo.MotorLigado) return;
            preenchendo = true;
            motor.Checked = jogo.MotorLigado;
            preenchendo = false;
            if (!motor.Checked) Dizer("O motor próprio falhou no jogo e se desligou. O motivo está em arcspot\\motor.log e camada.log.", true);
        }

        void MudarMotor()
        {
            var ligar = motor.Checked;
            Tentar(delegate { jogo.MudarMotor(ligar); }, ligar ? "Motor próprio ligado. Ele entra na próxima vez que abrir o jogo." : "Motor próprio desligado. O jogo volta ao caminho de sempre.");
            BeginInvoke(new Action(Atualizar));
        }

        // Pode mudar com o jogo aberto: a camada lê de novo a cada troca de resolução.
        void MudarEscala()
        {
            try
            {
                jogo.MudarEscala(escala.Checked);
                Dizer(escala.Checked ? "Escala ligada. Escolha uma resolução menor no jogo, em tela cheia." : "Escala desligada. Vale na próxima troca de resolução.", false);
            }
            catch (UnauthorizedAccessException) { Dizer("O Windows não deixou mexer na pasta do jogo. Abra o launcher como administrador.", true); }
            catch (IOException e) { Dizer("Não deu certo: " + e.Message, true); }
        }

        void MudarMod(Mod mod, CheckBox c)
        {
            var ligar = c.Checked;
            Tentar(delegate { jogo.Mudar(mod, ligar); }, mod.Nome + (ligar ? ": ligado." : ": desligado. Os arquivos ficaram em update_desligados."));
            BeginInvoke(new Action(Atualizar));
        }

        void EscolherPasta()
        {
            using (var d = new OpenFileDialog { Title = "Onde está o GTA IV?", Filter = "GTA IV|GTAIV.exe" })
            {
                if (d.ShowDialog(this) == DialogResult.OK) Abrir(Path.GetDirectoryName(d.FileName), true);
            }
        }

        void Jogar()
        {
            if (Jogo.Rodando()) { Dizer("O GTA IV já está aberto.", true); return; }
            if (!AtualizarCamada()) return;  // o motivo já está escrito embaixo
            Atualizar();
            try
            {
                jogo.AnotarMods();
                Process.Start("steam://rungameid/12210");
                Dizer("Abrindo pela Steam...", false);
            }
            catch (Exception e)
            {
                Dizer("Não consegui abrir pela Steam: " + e.Message, true);
            }
        }

        // Redesenha fora do jogo o quadro gravado nele. Com o jogo fechado, para os dois não dividirem a placa.
        void Repetir()
        {
            var programa = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, Jogo.NomeDoRepetidor);
            if (Jogo.Rodando()) { Dizer("O GTA IV está aberto. Feche o jogo e tente de novo.", true); return; }
            if (!File.Exists(programa)) { Dizer("Falta o " + Jogo.NomeDoRepetidor + " ao lado do launcher. Rode o compilar.bat de novo.", true); return; }
            var deste = jogo;
            try
            {
                File.Delete(Path.Combine(deste.PastaArcspot, "quadro.txt"));  // para nunca mostrar o resultado de outra vez
                var p = new Process { EnableRaisingEvents = true, SynchronizingObject = this };
                p.StartInfo = new ProcessStartInfo(programa, "\"" + deste.QuadroGravado + "\"") { UseShellExecute = false, CreateNoWindow = true };
                p.Exited += delegate
                {
                    repetindo = false;
                    MostrarMedicoes();
                    var resumo = deste.ResumoDoQuadro();
                    Dizer(resumo ?? "O " + Jogo.NomeDoRepetidor + " parou antes de terminar.", resumo == null || !resumo.StartsWith("Imagem "));
                    if (resumo != null && resumo.StartsWith("Imagem ")) Process.Start("explorer.exe", "\"" + deste.PastaArcspot + "\"");
                    p.Dispose();
                };
                p.Start();
                repetindo = true;
                repetir.Enabled = false;
                Dizer("Repetindo o quadro. Leva cerca de um minuto; evite usar o computador.", false);
            }
            catch (UnauthorizedAccessException) { Dizer("O Windows não deixou mexer na pasta do jogo. Abra o launcher como administrador.", true); }
            catch (Exception e) { Dizer("Não deu certo: " + e.Message, true); }
        }

        // Conta o que há dentro do quadro gravado, sem desenhar nada. Pode ser com o jogo aberto.
        void Analisar()
        {
            var programa = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, Jogo.NomeDoAnalisador);
            if (!File.Exists(programa)) { Dizer("Falta o " + Jogo.NomeDoAnalisador + " ao lado do launcher. Rode o compilar.bat do zip da versão.", true); return; }
            var deste = jogo;
            try
            {
                var p = new Process { EnableRaisingEvents = true, SynchronizingObject = this };
                // Com o --html ele não abre a página nem espera um Enter: quem faz isso é o launcher.
                p.StartInfo = new ProcessStartInfo(programa, "\"" + deste.QuadroGravado + "\" --html \"" + deste.PaginaDaAnalise + "\"")
                    { UseShellExecute = false, CreateNoWindow = true, RedirectStandardError = true, StandardErrorEncoding = Encoding.UTF8 };
                p.Exited += delegate
                {
                    analisando = false;
                    MostrarMedicoes();
                    var certo = p.ExitCode == 0;
                    Dizer(certo ? "Análise pronta. Ela fica em quadro_analise.html, na pasta arcspot do jogo." : Jogo.ErroDaAnalise(p.StandardError.ReadToEnd()), !certo);
                    p.Dispose();
                    if (certo) Process.Start("explorer.exe", "\"" + deste.PaginaDaAnalise + "\"");
                };
                p.Start();
                analisando = true;
                analisar.Enabled = false;
                Dizer("Analisando o quadro...", false);
            }
            catch (Exception e) { Dizer("Não deu certo: " + e.Message, true); }
        }

        // ------------------------------------------------------------ início

        [DllImport("user32.dll")]
        static extern bool SetProcessDPIAware();

        [STAThread]
        public static void Main(string[] args)
        {
            try { SetProcessDPIAware(); } catch (Exception) { }  // só deixa o texto nítido em tela com zoom
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            string pasta = args.Length > 0 ? args[0] : null;
            try { if (pasta == null && File.Exists(Config)) pasta = File.ReadAllText(Config).Trim(); } catch (IOException) { }
            if (string.IsNullOrEmpty(pasta) || !File.Exists(Path.Combine(pasta, "GTAIV.exe"))) pasta = Jogo.Procurar();
            Application.Run(new Janela(pasta));
        }
    }
}
