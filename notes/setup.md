# Setup commands (need sudo; run yourself)

## LaTeX (proposal, reports)
sudo apt install -y texlive-latex-base texlive-latex-extra texlive-fonts-recommended latexmk
cd proposal && latexmk -pdf proposal.tex

## BPF toolchain
sudo apt install -y clang llvm libbpf-dev libelf-dev zlib1g-dev pkg-config make git
# scx common headers + baseline schedulers (scx_bpfland):
git clone https://github.com/sched-ext/scx.git ~/dev/school/cse506/third_party/scx
# Rust toolchain + meson needed to build scx_bpfland (see scx README)

## GNOME focus extension (spike)
# Extension installed at ~/.local/share/gnome-shell/extensions/focus-dbus@cse506
# Wayland: log out and back in, then:
gnome-extensions enable focus-dbus@cse506
gdbus call --session --dest org.gnome.Shell --object-path /org/cse506/Focus --method org.cse506.Focus.GetFocused
# Expected: (pid, 'wm_class', 'title')

## Proposal
# Replace YOUR NAME in proposal/proposal.tex author block.
