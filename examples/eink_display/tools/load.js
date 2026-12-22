// SPDX-License-Identifier: BSD-3-Clause
// Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
// Loads and starts the R5F program over the LaunchPad's XDS110 debugger.
// Called by run_board.py: run.sh load.js <ccxml> <program.out>
const ds = initScripting();
ds.setScriptingTimeout(60000);
const [ccxml, out] = process.argv.slice(-2);
ds.configure(ccxml);
const session = ds.openSession(/MAIN_Cortex_R5_0_0/);
session.target.connect();
session.memory.loadProgram(out);
session.target.run(false);
console.log("program running");
session.target.disconnect();
ds.shutdown();
