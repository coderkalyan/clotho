// Reduced-capacity replacement for the firtool-generated DRAM array
// (rtl_replaced/mem_33554432x64.sv: reg [63:0] Memory[0:33554431], 256 MiB at
// 0x8000_0000) inside TestHarness.mem.srams.mem_ext. Ports, per-byte write
// masks and the registered read are identical to the generated module.
//
// Why: with the 256 MiB array clotho is OOM-killed by a 3500M cgroup cap ~31 s
// into compiling the design (its memory grows ~70 bytes per array word: 2.3 GB at
// 2**21 words, 3.4 GB at 2**24, over the cap at 2**25). With this model the same
// design compiles and runs inside the cap. The DUT and the rest of the harness are unchanged.
//
// Capacity is 2**AW words (default 2**21 words = 16 MiB at 0x8000_0000); the
// firmware image and stack live in the first 256 KiB. An access beyond the
// backing store is a harness bug, not something to alias silently, so it is
// reported and ends the run.
module mem_33554432x64(
  input  [24:0] R0_addr,
  input         R0_en,
                R0_clk,
  output [63:0] R0_data,
  input  [24:0] W0_addr,
  input         W0_en,
                W0_clk,
  input  [63:0] W0_data,
  input  [7:0]  W0_mask
);

  localparam integer AW = 21;

  reg [63:0] Memory[0:(1 << AW) - 1];
  reg        _R0_en_d0;
  reg [24:0] _R0_addr_d0;

  always @(posedge R0_clk) begin
    _R0_en_d0 <= R0_en;
    _R0_addr_d0 <= R0_addr;
  end

  always @(posedge W0_clk) begin
    if (W0_en & W0_mask[0])
      Memory[W0_addr[AW-1:0]][32'h0 +: 8] <= W0_data[7:0];
    if (W0_en & W0_mask[1])
      Memory[W0_addr[AW-1:0]][32'h8 +: 8] <= W0_data[15:8];
    if (W0_en & W0_mask[2])
      Memory[W0_addr[AW-1:0]][32'h10 +: 8] <= W0_data[23:16];
    if (W0_en & W0_mask[3])
      Memory[W0_addr[AW-1:0]][32'h18 +: 8] <= W0_data[31:24];
    if (W0_en & W0_mask[4])
      Memory[W0_addr[AW-1:0]][32'h20 +: 8] <= W0_data[39:32];
    if (W0_en & W0_mask[5])
      Memory[W0_addr[AW-1:0]][32'h28 +: 8] <= W0_data[47:40];
    if (W0_en & W0_mask[6])
      Memory[W0_addr[AW-1:0]][32'h30 +: 8] <= W0_data[55:48];
    if (W0_en & W0_mask[7])
      Memory[W0_addr[AW-1:0]][32'h38 +: 8] <= W0_data[63:56];
  end

  assign R0_data = _R0_en_d0 ? Memory[_R0_addr_d0[AW-1:0]] : 64'bx;

  // Out-of-capacity accesses are reported, not aliased.
  always @(posedge W0_clk) begin
    if (W0_en && |W0_addr[24:AW]) begin
      $write("\n*** DRAM write beyond the %0d-word backing store: word address 0x%h ***\n",
             1 << AW, W0_addr);
      $finish;
    end
  end

  always @(posedge R0_clk) begin
    if (R0_en && |R0_addr[24:AW]) begin
      $write("\n*** DRAM read beyond the %0d-word backing store: word address 0x%h ***\n",
             1 << AW, R0_addr);
      $finish;
    end
  end

endmodule
