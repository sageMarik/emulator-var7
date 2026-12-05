(() => {
    "use strict";

    // DOM-элементы
    const presetSelect = document.getElementById("presetSelect");
    const btnLoadFile = document.getElementById("btnLoadFile");
    const fileInput = document.getElementById("fileInput");
    const btnSaveAsm = document.getElementById("btnSaveAsm");
    const btnGrade = document.getElementById("btnGrade");
    const gradeLabel = document.getElementById("gradeLabel");

    const btnAssemble = document.getElementById("btnAssemble");
    const btnStepBack = document.getElementById("btnStepBack");
    const btnStep = document.getElementById("btnStep");
    const btnAuto = document.getElementById("btnAuto");
    const labelAuto = document.getElementById("labelAuto");
    const speedRange = document.getElementById("speedRange");
    const speedLabel = document.getElementById("speedLabel");
    const btnRun = document.getElementById("btnRun");
    const btnReset = document.getElementById("btnReset");
    const btnDownloadLog = document.getElementById("btnDownloadLog");
    const btnClearBreakpoints = document.getElementById("btnClearBreakpoints");

    const statusBanner = document.getElementById("statusBanner");
    const statusText = document.getElementById("statusText");
    const statSteps = document.getElementById("statSteps");
    const statPC = document.getElementById("statPC");
    const statCpuState = document.getElementById("statCpuState");

    const asmEditor = document.getElementById("asmEditor");
    const lineNumbers = document.getElementById("lineNumbers");
    const asmStats = document.getElementById("asmStats");

    const irHex = document.getElementById("irHex");
    const irDisasm = document.getElementById("irDisasm");
    const nextPcTag = document.getElementById("nextPcTag");
    const nextInstrDisasm = document.getElementById("nextInstrDisasm");
    const irBitRuler = document.getElementById("irBitRuler");

    const fOpcode = document.getElementById("fOpcode");
    const fMode = document.getElementById("fMode");
    const fOp1 = document.getElementById("fOp1");
    const fOp2 = document.getElementById("fOp2");
    const fOp3 = document.getElementById("fOp3");

    const aluIn1 = document.getElementById("aluIn1");
    const aluIn2 = document.getElementById("aluIn2");
    const aluOut = document.getElementById("aluOut");
    const aluJump = document.getElementById("aluJump");

    const chkAllImem = document.getElementById("chkAllImem");
    const imemBody = document.getElementById("imemBody");
    const imemTools = document.getElementById("imemTools");
    const stepLogView = document.getElementById("stepLogView");

    const rfRawBin = document.getElementById("rfRawBin");
    const flagSF = document.getElementById("flagSF");
    const flagZF = document.getElementById("flagZF");
    const flagOF = document.getElementById("flagOF");
    const flagCF = document.getElementById("flagCF");

    const regFormatTabs = document.getElementById("regFormatTabs");
    const regsGrid = document.getElementById("regsGrid");
    const pairR8R7 = document.getElementById("pairR8R7");
    const pairR5R4 = document.getElementById("pairR5R4");

    const dmemJumpInput = document.getElementById("dmemJumpInput");
    const chkAllDmem = document.getElementById("chkAllDmem");
    const dmemBody = document.getElementById("dmemBody");

    let presets = [];
    let currentState = null;
    let regFormat = "signed";
    let autoTimer = null;
    let isBusy = false;

    // Восстановление выбранной темы (Бумага / Графит)
    function syncGradeLabel(grade) {
        if (gradeLabel) {
            gradeLabel.textContent = grade === "graphite" ? "Бумага" : "Графит";
        }
    }

    const savedGrade = localStorage.getItem("emu_grade") || "paper";
    if (savedGrade === "graphite" || savedGrade === "paper") {
        document.documentElement.setAttribute("data-grade", savedGrade);
        syncGradeLabel(savedGrade);
    }

    btnGrade.addEventListener("click", () => {
        const cur = document.documentElement.getAttribute("data-grade") || "paper";
        const next = cur === "paper" ? "graphite" : "paper";
        document.documentElement.setAttribute("data-grade", next);
        localStorage.setItem("emu_grade", next);
        syncGradeLabel(next);
    });

    function toHex32(val) {
        return "0x" + (val >>> 0).toString(16).toUpperCase().padStart(8, "0");
    }

    function escapeHtml(str) {
        return String(str)
            .replace(/&/g, "&amp;")
            .replace(/</g, "&lt;")
            .replace(/>/g, "&gt;");
    }

    function setStatus(msg, isError = false) {
        statusText.textContent = msg;
        statusBanner.classList.toggle("status-error", isError);
    }

    function updateLineNumbers() {
        const lines = asmEditor.value.split("\n").length;
        let out = "";
        for (let i = 1; i <= lines; i++) {
            out += i + (i < lines ? "\n" : "");
        }
        lineNumbers.textContent = out;
    }

    asmEditor.addEventListener("input", updateLineNumbers);
    asmEditor.addEventListener("scroll", () => {
        lineNumbers.scrollTop = asmEditor.scrollTop;
    });
    asmEditor.addEventListener("keydown", (e) => {
        if (e.key === "Tab") {
            e.preventDefault();
            const start = asmEditor.selectionStart;
            const end = asmEditor.selectionEnd;
            asmEditor.value = asmEditor.value.substring(0, start) + "    " + asmEditor.value.substring(end);
            asmEditor.selectionStart = asmEditor.selectionEnd = start + 4;
            updateLineNumbers();
        }
    });

    // Переключение вкладок центральной нижней панели
    document.querySelectorAll(".subtab").forEach((tab) => {
        tab.addEventListener("click", () => {
            document.querySelectorAll(".subtab").forEach((t) => t.classList.remove("active"));
            document.querySelectorAll(".center-pane").forEach((p) => p.classList.remove("active"));
            tab.classList.add("active");
            const targetId = tab.dataset.centerTab;
            document.getElementById(targetId).classList.add("active");
            imemTools.style.visibility = targetId === "imemPane" ? "visible" : "hidden";
        });
    });

    regFormatTabs.querySelectorAll(".seg-btn").forEach((btn) => {
        btn.addEventListener("click", () => {
            regFormatTabs.querySelectorAll(".seg-btn").forEach((b) => b.classList.remove("active"));
            btn.classList.add("active");
            regFormat = btn.dataset.fmt;
            if (currentState) renderRegisters(currentState);
        });
    });

    async function apiCall(path, method = "GET", bodyObj = null) {
        const opts = { method, headers: {} };
        if (bodyObj !== null) {
            opts.headers["Content-Type"] = "application/json";
            opts.body = JSON.stringify(bodyObj);
        }
        const resp = await fetch(path, opts);
        return await resp.json();
    }

    // Отрисовка 32 бит в чертёжной шкале
    function renderBitRuler(irWord) {
        const u = irWord >>> 0;
        const fieldSepBits = new Set([28, 26, 22, 18]);
        let html = "";
        for (let bit = 31; bit >= 0; bit--) {
            const bVal = (u >>> bit) & 1;
            const classes = ["ds-bit"];
            if (bVal === 1) classes.push("is-one");
            if (fieldSepBits.has(bit)) classes.push("field-sep");
            html += `<span class="${classes.join(" ")}" title="Бит ${bit}: ${bVal}">${bVal}</span>`;
        }
        irBitRuler.innerHTML = html;
    }

    // Регистровый файл R1..R8
    function renderRegisters(st) {
        const changed = new Set(st.changedRegs || []);
        let html = "";
        for (const r of st.regs) {
            let main = String(r.sval);
            let sub = r.hex;
            if (regFormat === "hex") {
                main = r.hex;
                sub = String(r.sval);
            } else if (regFormat === "unsigned") {
                main = String(r.uval);
                sub = r.hex;
            }

            html += `<div class="reg-row ${changed.has(r.idx) ? "changed" : ""}" data-reg="${r.idx}" title="Двойной клик — изменить ${r.name}">
                <span class="reg-id">${r.name}</span>
                <span class="reg-vals">
                    <span class="reg-main">${main}</span>
                    <span class="reg-sub">${sub}</span>
                </span>
            </div>`;
        }
        regsGrid.innerHTML = html;

        regsGrid.querySelectorAll(".reg-row").forEach((row) => {
            row.addEventListener("dblclick", async () => {
                const idx = Number(row.dataset.reg);
                const cur = st.regs[idx].sval;
                const input = prompt(`Новое значение регистра R${idx + 1} (int32 или 0xHEX):`, String(cur));
                if (input === null || input.trim() === "") return;
                const parsed = Number(input.trim());
                if (!Number.isFinite(parsed)) return;
                const res = await apiCall("/api/edit_reg", "POST", { reg: idx, value: parsed | 0 });
                if (res.state) applyState(res.state, `Регистр R${idx + 1} установлен в ${parsed | 0}`);
            });
        });

        pairR8R7.textContent = `${st.pairR8R7}  (${st.pairR8R7Hex})`;
        pairR5R4.textContent = `${st.pairR5R4}  (${st.pairR5R4Hex})`;
    }

    function setFlagBit(el, val) {
        el.classList.toggle("active", val === 1);
        el.querySelector(".rf-val").textContent = String(val);
    }

    function renderFlags(rf) {
        rfRawBin.textContent = "0b" + (rf.raw & 0xF).toString(2).padStart(4, "0");
        setFlagBit(flagSF, rf.sf);
        setFlagBit(flagZF, rf.zf);
        setFlagBit(flagOF, rf.of);
        setFlagBit(flagCF, rf.cf);
    }

    // Таблица IMEM
    function renderImem(st) {
        const bpSet = new Set(st.breakpoints || []);
        const listingMap = new Map();
        for (const item of st.listing || []) {
            listingMap.set(item.addr, item);
        }

        const showAll = chkAllImem.checked;
        const limit = showAll ? 1024 : Math.max(st.textSize, (st.pc || 0) + 1, 1);

        let html = "";
        for (let addr = 0; addr < limit; addr++) {
            const item = listingMap.get(addr);
            const word = st.imemWords[addr] >>> 0;
            const hex = toHex32(word);
            const labels = (st.textLabels && st.textLabels[String(addr)]) || [];
            const labelBadges = labels.map((l) => `<span class="sym-tag">${escapeHtml(l)}:</span>`).join("");

            const instrText = item ? item.source : (word === 0 ? "NOP" : "");
            const isPc = addr === st.pc && !st.halted;
            const isBp = bpSet.has(addr);

            html += `<tr class="${isPc ? "row-pc" : ""}" data-imem-addr="${addr}">
                <td class="c-bp"><span class="bp-dot ${isBp ? "active" : ""}" data-bp="${addr}" title="Точка останова IMEM[${addr}]"></span></td>
                <td class="c-addr">${addr}</td>
                <td class="c-lbl">${labelBadges}</td>
                <td class="c-hex">${hex}</td>
                <td class="c-ins">${escapeHtml(instrText)}</td>
            </tr>`;
        }
        imemBody.innerHTML = html;

        imemBody.querySelectorAll(".bp-dot").forEach((dot) => {
            dot.addEventListener("click", async (e) => {
                e.stopPropagation();
                const addr = Number(dot.dataset.bp);
                const res = await apiCall("/api/breakpoint", "POST", { address: addr });
                if (res.state) applyState(res.state);
            });
        });

        const pcRow = imemBody.querySelector("tr.row-pc");
        if (pcRow) {
            pcRow.scrollIntoView({ block: "nearest" });
        }
    }

    // Таблица DMEM
    function renderDmem(st) {
        const showAll = chkAllDmem.checked;
        let maxNonZero = st.dataSize || 0;
        for (let i = 0; i < st.dmemWords.length; i++) {
            if (st.dmemWords[i] !== 0) maxNonZero = Math.max(maxNonZero, i + 1);
        }
        if (st.lastMemRead >= 0) maxNonZero = Math.max(maxNonZero, st.lastMemRead + 1);
        if (st.lastMemWrite >= 0) maxNonZero = Math.max(maxNonZero, st.lastMemWrite + 1);

        const count = showAll ? 1024 : Math.min(1024, Math.max(maxNonZero + 6, 24));

        const baseLabels = [];
        if (st.dataLabels) {
            for (const [addrStr, names] of Object.entries(st.dataLabels)) {
                baseLabels.push({ addr: Number(addrStr), name: names[0] });
            }
            baseLabels.sort((a, b) => a.addr - b.addr);
        }

        const ptrLimit = Math.max(st.dataSize + 4, maxNonZero);
        const regPointers = new Map();
        if (st.stepCount > 0 && ptrLimit > 0) {
            for (const r of st.regs) {
                if (r.sval >= 0 && r.sval < ptrLimit) {
                    if (r.idx === 1 || r.idx === 2 || r.sval === st.lastMemRead || r.sval === st.lastMemWrite) {
                        if (!regPointers.has(r.sval)) regPointers.set(r.sval, []);
                        regPointers.get(r.sval).push(r.name);
                    }
                }
            }
        }

        let html = "";
        for (let addr = 0; addr < count; addr++) {
            const sval = st.dmemWords[addr] | 0;
            const hex = toHex32(sval);

            let labelHtml = "";
            const exact = st.dataLabels && st.dataLabels[String(addr)];
            if (exact) {
                labelHtml += exact.map((n) => `<span class="sym-tag">${escapeHtml(n)}</span>`).join("");
            } else if (addr < st.dataSize && baseLabels.length > 0) {
                let prev = null;
                for (const b of baseLabels) {
                    if (b.addr <= addr) prev = b;
                }
                if (prev) {
                    labelHtml += `<span class="sym-offset">${escapeHtml(prev.name)}+${addr - prev.addr}</span>`;
                }
            }

            const ptrs = regPointers.get(addr);
            if (ptrs) {
                labelHtml += ptrs.map((p) => `<span class="ptr-mark">&larr;${p}</span>`).join("");
            }

            const isRead = addr === st.lastMemRead;
            const isWrite = addr === st.lastMemWrite;
            const rowCls = isWrite ? "dmem-write" : (isRead ? "dmem-read" : "");
            const rwBadge = isWrite
                ? `<span class="op-tag op-tag-write">запись</span>`
                : (isRead ? `<span class="op-tag">чтение</span>` : "");

            html += `<tr class="${rowCls}" id="dmem-row-${addr}">
                <td class="c-addr">${addr}</td>
                <td class="c-lbl">${labelHtml}</td>
                <td class="c-val editable-cell" data-dmem-addr="${addr}" title="Двойной клик — изменить DMEM[${addr}]">${sval}${rwBadge}</td>
                <td class="c-hex">${hex}</td>
            </tr>`;
        }
        dmemBody.innerHTML = html;

        dmemBody.querySelectorAll(".editable-cell").forEach((cell) => {
            cell.addEventListener("dblclick", async () => {
                const addr = Number(cell.dataset.dmemAddr);
                const cur = st.dmemWords[addr] | 0;
                const input = prompt(`Новое значение DMEM[${addr}] (int32 или 0xHEX):`, String(cur));
                if (input === null || input.trim() === "") return;
                const parsed = Number(input.trim());
                if (!Number.isFinite(parsed)) return;
                const res = await apiCall("/api/edit_dmem", "POST", { address: addr, value: parsed | 0 });
                if (res.state) applyState(res.state, `Ячейка DMEM[${addr}] установлена в ${parsed | 0}`);
            });
        });
    }

    function applyState(st, customMsg = null) {
        currentState = st;

        statSteps.textContent = String(st.stepCount);
        statPC.textContent = String(st.pc);

        statCpuState.classList.remove("is-halted", "is-error");
        if (!st.assembled) {
            statCpuState.textContent = "Ошибка сборки";
            statCpuState.classList.add("is-error");
        } else if (st.halted) {
            statCpuState.textContent = "Остановлен · HALT";
            statCpuState.classList.add("is-halted");
            stopAutoStep();
        } else if (autoTimer) {
            statCpuState.textContent = "Автошаг";
        } else {
            statCpuState.textContent = st.stepCount === 0 ? "Готов" : "Пауза";
        }

        if (st.error) {
            setStatus(`Ошибка ассемблера: ${st.error}`, true);
        } else if (customMsg) {
            setStatus(customMsg, false);
        } else if (st.halted) {
            setStatus(`Процессор остановлен по HALT · выполнено тактов: ${st.stepCount}`, false);
        } else {
            setStatus(`Ядро C++17 готово · ${st.textSize} команд в IMEM, ${st.dataSize} слов в DMEM`, false);
        }

        asmStats.textContent = `${st.textSize} команд · ${st.dataSize} слов`;

        btnStepBack.disabled = !st.canStepBack;
        btnStep.disabled = !st.assembled || st.halted;
        btnRun.disabled = !st.assembled || st.halted;
        btnAuto.disabled = !st.assembled || st.halted;

        irHex.textContent = st.irHex;
        irDisasm.textContent = st.stepCount === 0 ? "—" : st.irDisasm;
        nextPcTag.textContent = `IMEM[${st.pc}]`;
        nextInstrDisasm.textContent = st.halted ? "HALT" : st.nextDisasm;

        const wordForBits = st.stepCount === 0 ? (st.nextWord >>> 0) : (st.ir >>> 0);
        renderBitRuler(wordForBits);

        const f = st.irFields;
        const modeShort = { REG: "REG", IMMEDIATE: "IMM", DIRECT: "DIR", INDIRECT: "IND" }[f.modeName] || f.modeName;
        const modeBin = (f.mode & 3).toString(2).padStart(2, "0");
        fOpcode.textContent = `${f.opcode} · ${f.opcodeName}`;
        fMode.textContent = `${modeBin} · ${modeShort}`;
        fOp1.textContent = `R${f.op1 + 1} (${f.op1})`;
        fOp2.textContent = `R${f.op2 + 1} (${f.op2})`;
        fOp3.textContent = `${f.imm18} (0x${(f.op3 >>> 0).toString(16).toUpperCase()})`;

        aluIn1.textContent = String(st.alu.in1 | 0);
        aluIn2.textContent = String(st.alu.in2 | 0);
        if (f.opcodeName === "MUL") {
            aluOut.textContent = `Hi=${st.alu.mulHigh | 0}, Lo=${st.alu.mulLow | 0}`;
        } else {
            aluOut.textContent = `${st.alu.result | 0} (${toHex32(st.alu.result)})`;
        }
        aluJump.textContent = st.alu.jumpTaken ? "Принят" : "Нет";

        renderFlags(st.rf);
        renderRegisters(st);
        renderImem(st);
        renderDmem(st);

        stepLogView.textContent = st.lastStepLog ||
            "Программа загружена в память. Нажмите «Шаг» (F10) или «До конца» (F5) для трассировки тактов.";
    }

    function stopAutoStep() {
        if (autoTimer) {
            clearInterval(autoTimer);
            autoTimer = null;
        }
        labelAuto.textContent = "Авто";
        btnAuto.classList.remove("is-running");
    }

    function startAutoStep() {
        if (!currentState || !currentState.assembled || currentState.halted) return;
        const sps = Number(speedRange.value) || 6;
        const intervalMs = Math.max(30, Math.round(1000 / sps));
        labelAuto.textContent = "Пауза";
        btnAuto.classList.add("is-running");

        autoTimer = setInterval(async () => {
            if (isBusy) return;
            if (!currentState || currentState.halted) {
                stopAutoStep();
                return;
            }
            isBusy = true;
            try {
                const res = await apiCall("/api/step", "POST");
                if (res.state) {
                    applyState(res.state);
                    const bpSet = new Set(res.state.breakpoints || []);
                    if (bpSet.has(res.state.pc) && !res.state.halted) {
                        stopAutoStep();
                        setStatus(`Остановка на точке останова IMEM[${res.state.pc}]`, false);
                    }
                }
            } finally {
                isBusy = false;
            }
        }, intervalMs);
    }

    speedRange.addEventListener("input", () => {
        speedLabel.textContent = `${speedRange.value}/с`;
        if (autoTimer) {
            stopAutoStep();
            startAutoStep();
        }
    });

    btnAssemble.addEventListener("click", async () => {
        stopAutoStep();
        const res = await apiCall("/api/assemble", "POST", { source: asmEditor.value });
        if (res.state) {
            applyState(res.state, res.ok ? `Сборка завершена · ${res.state.textSize} команд, ${res.state.dataSize} слов` : null);
        }
    });

    btnStep.addEventListener("click", async () => {
        stopAutoStep();
        const res = await apiCall("/api/step", "POST");
        if (res.state) applyState(res.state);
    });

    btnStepBack.addEventListener("click", async () => {
        stopAutoStep();
        const res = await apiCall("/api/step_back", "POST");
        if (res.state) applyState(res.state, `Возврат к такту ${res.state.stepCount}`);
    });

    btnAuto.addEventListener("click", () => {
        if (autoTimer) {
            stopAutoStep();
            if (currentState) applyState(currentState, "Автошаг остановлен");
        } else {
            startAutoStep();
        }
    });

    btnRun.addEventListener("click", async () => {
        stopAutoStep();
        const res = await apiCall("/api/run", "POST");
        if (res.state) {
            const msg = res.stoppedAtBreakpoint
                ? `Точка останова на IMEM[${res.state.pc}] · такт ${res.state.stepCount}`
                : (res.hitStepLimit ? "Достигнут предел шагов выполнения" : null);
            applyState(res.state, msg);
        }
    });

    btnReset.addEventListener("click", async () => {
        stopAutoStep();
        const res = await apiCall("/api/reset", "POST");
        if (res.state) applyState(res.state, "Процессор и память сброшены");
    });

    btnClearBreakpoints.addEventListener("click", async () => {
        const res = await apiCall("/api/clear_breakpoints", "POST");
        if (res.state) applyState(res.state, "Точки останова очищены");
    });

    btnDownloadLog.addEventListener("click", () => {
        window.open("/api/log", "_blank");
    });

    chkAllImem.addEventListener("change", () => {
        if (currentState) renderImem(currentState);
    });

    chkAllDmem.addEventListener("change", () => {
        if (currentState) renderDmem(currentState);
    });

    dmemJumpInput.addEventListener("change", () => {
        const addr = Number(dmemJumpInput.value);
        if (!Number.isFinite(addr) || addr < 0 || addr >= 1024) return;
        if (!chkAllDmem.checked && addr >= 24) {
            chkAllDmem.checked = true;
            if (currentState) renderDmem(currentState);
        }
        const row = document.getElementById(`dmem-row-${addr}`);
        if (row) {
            row.scrollIntoView({ behavior: "smooth", block: "center" });
        }
    });

    btnLoadFile.addEventListener("click", () => fileInput.click());
    fileInput.addEventListener("change", async (e) => {
        const file = e.target.files[0];
        if (!file) return;
        const text = await file.text();
        asmEditor.value = text;
        updateLineNumbers();
        presetSelect.value = "";
        const res = await apiCall("/api/assemble", "POST", { source: text });
        if (res.state) applyState(res.state, `Открыт и собран файл ${file.name}`);
        fileInput.value = "";
    });

    btnSaveAsm.addEventListener("click", () => {
        const blob = new Blob([asmEditor.value], { type: "text/plain;charset=utf-8" });
        const url = URL.createObjectURL(blob);
        const a = document.createElement("a");
        a.href = url;
        a.download = (presetSelect.value || "program_var7") + ".asm";
        a.click();
        URL.revokeObjectURL(url);
    });

    presetSelect.addEventListener("change", async () => {
        stopAutoStep();
        const selected = presets.find((p) => p.id === presetSelect.value);
        if (!selected) return;
        asmEditor.value = selected.source;
        updateLineNumbers();
        const res = await apiCall("/api/assemble", "POST", { source: selected.source });
        if (res.state) applyState(res.state, `Выбрана программа: ${selected.name}`);
    });

    window.addEventListener("keydown", (e) => {
        if (e.ctrlKey && e.key === "Enter") {
            e.preventDefault();
            btnAssemble.click();
        } else if (e.key === "F10") {
            e.preventDefault();
            if (!btnStep.disabled) btnStep.click();
        } else if (e.key === "F5") {
            e.preventDefault();
            if (!btnRun.disabled) btnRun.click();
        }
    });

    async function init() {
        try {
            const pData = await apiCall("/api/presets");
            presets = pData.presets || [];
            presetSelect.innerHTML = `<option value="">Пользовательский код</option>` +
                presets.map((p) => `<option value="${escapeHtml(p.id)}">${escapeHtml(p.name)}</option>`).join("");

            if (presets.length > 0) {
                presetSelect.value = presets[0].id;
                asmEditor.value = presets[0].source;
                updateLineNumbers();
                const res = await apiCall("/api/assemble", "POST", { source: presets[0].source });
                if (res.state) applyState(res.state);
            } else {
                const st = await apiCall("/api/state");
                applyState(st);
            }
        } catch (err) {
            setStatus(`Нет соединения с C++ сервером: ${err.message}`, true);
        }
    }

    init();
})();
