# CSE 506: Operating Systems — Fall 2026
## Project: Custom Linux Scheduler Using eBPF (v1.0)

Individual project · 20% of course grade. Source: `project.pdf`.

---

## 1. Overview

Design, implement, demonstrate, and evaluate a custom Linux scheduler using **eBPF** and **sched_ext**. Focus is on understanding scheduling behavior and conducting meaningful experiments, not on coding difficulty.

- Must be completed **individually** (supersedes earlier announcement permitting groups of two).
- AI-assisted implementation is allowed (see Section 5).

## 2. Requirements

| Phase | Requirement |
|---|---|
| **Design** | Propose a scheduling policy or a meaningful modification to an existing one; explain its goal and rationale. |
| **Implement** | Build and run the policy with Linux `sched_ext`. |
| **Evaluate** | Use suitable workloads and metrics; compare against at least one baseline (e.g., default Linux scheduler or an existing sched_ext scheduler). |
| **Analyze** | Explain observed results, design trade-offs, and limitations. |

> Running an unmodified example scheduler does **not** meet the project requirements.

## 3. Deadlines and Grading

| Deliverable | Due date | Grade | Limit |
|---|---|---|---|
| Proposal | Fri, Oct 30, 2026 | 1% | 2 pages max |
| Progress Report | Fri, Nov 13, 2026 | 4% | 3 pages max |
| Final Video Demo | Fri, Dec 11, 2026 | 5% | 5 minutes max |
| Final Project Report | Fri, Dec 11, 2026 | 10% | 5 pages max |
| **Total** | | **20%** | |

## 4. Submission Format and Deliverables

### Written submissions
- Written in **LaTeX**, submitted as PDF.
- Use the official **USENIX LaTeX template** with **OSDI '27** formatting requirements.
- Standard two-column, 10-point, U.S.-letter format. Do not alter fonts, margins, or template to fit extra content.
- Page limits **include** figures, tables, screenshots, and references.
- Include your name; OSDI anonymization and review rules do not apply.

### 4.1 Proposal — Oct 30 (1%)
Less than 2 pages. Describe:
- Motivation and scheduling problem.
- Proposed policy or modification.
- Evaluation plan: workloads, metrics, and baseline(s).
- Expected outcomes and challenges.

Implementation results are not required; the plan may evolve.

### 4.2 Progress Report — Nov 13 (4%)
At most 3 pages. Describe current design, implementation progress, challenges, preliminary results (if available), and remaining work.

**Required screenshot:** show that your own work-in-progress eBPF-based scheduler has been added and executed successfully. A debug message from a scheduler callback is sufficient; the screenshot must clearly show evidence that the callback ran. A complete scheduler or performance evaluation is not required yet.

### 4.3 Final Video Demo — Dec 11 (5%)
Zoom recording, at most 5 minutes, showing:
1. Brief, high-level description of the scheduling algorithm.
2. The workload used in the demonstration.
3. A working demo of the scheduler running the workload.

Goal: show the scheduler works. No detailed code walkthrough or performance analysis needed (those belong in the report). Slides or code alone do not replace a running demo.

Include an accessible Zoom recording link in the final report. Verify the instructor can view it without requesting permission.

### 4.4 Final Project Report — Dec 11 (10%)
At most 5 pages. Include:
1. **Introduction:** problem, motivation, contributions.
2. **Background:** relevant scheduling concepts and prior approaches.
3. **Design and implementation:** policy, key decisions, technical details.
4. **Evaluation:** setup, workloads, baselines, metrics, quantitative results.
5. **Discussion:** explain results, trade-offs, limitations.
6. **Conclusion and references.**

Also:
- Include the Zoom demo link.
- Provide access to the implementation with build/run instructions sufficient to reproduce key results.

Assessed chiefly on **technical and analytical depth**: explain *why* the scheduler behaves as observed, not just what the numbers show. Rigorous experiments and clear reasoning matter more than implementation complexity.

## 5. AI Tools and Individual Work

AI tools permitted for design, coding, debugging, and testing (e.g., ChatGPT, Claude, GitHub Copilot). Software development skill is not the primary grading criterion:
- **Video (5%):** demonstrate a working scheduler.
- **Final report (10%):** demonstrate technical understanding, sound evaluation, analytical insight.

You must independently choose the project direction, verify the implementation, conduct and analyze experiments, and prepare deliverables. General discussion with classmates and use of public examples are allowed, but all submissions are individual. Acknowledge borrowed code and external sources; distinguish your contributions. You are responsible for understanding any AI-generated code and for the correctness of your results.

> A simple, well-tested scheduler with insightful analysis may earn a stronger grade than a complex scheduler with weak evidence.

---

## Local environment (checked 2026-10-27)

| Item | Value |
|---|---|
| OS | Ubuntu 24.04.4 LTS |
| Kernel | 7.0.0-38-generic |
| `CONFIG_SCHED_CLASS_EXT` | `y` |
| `CONFIG_DEBUG_INFO_BTF` | `y` |
| `/sys/kernel/sched_ext/state` | `disabled` (no scx scheduler loaded; ready to attach) |
| Root filesystem | ext4 on `/dev/sdb5` |
| CPU | Intel i5-10400, 6 cores / 12 threads |
| RAM | 15 GiB |
| GPU | AMD Radeon RX 5600/5700 series (Navi 10) |
| Tooling present | `bpftool` |
| Tooling missing | `clang`, `scx` userspace schedulers (`scx_simple`, `scx_rusty`, …) |
