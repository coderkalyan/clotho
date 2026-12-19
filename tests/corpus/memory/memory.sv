`timescale 1ns/1ps

// A synchronous single-port RAM with byte enables and read-during-write returning the
// old word, a register file with two read ports, and a ROM filled by $readmemh with an
// address range. Compared by printed output only: Icarus dumps no array elements.
module ram #(parameter int AW = 4) (
  input  logic          clk, we,
  input  logic [3:0]    be,
  input  logic [AW-1:0] addr,
  input  logic [31:0]   wdata,
  output logic [31:0]   rdata
);
  logic [31:0] mem [0:(1<<AW)-1];
  always_ff @(posedge clk) begin
    rdata <= mem[addr];
    if (we)
      for (int i = 0; i < 4; i++)
        if (be[i]) mem[addr][8*i +: 8] <= wdata[8*i +: 8];
  end
endmodule

module regfile (
  input  logic        clk, we,
  input  logic [2:0]  wa, ra0, ra1,
  input  logic [15:0] wd,
  output logic [15:0] rd0, rd1
);
  logic [15:0] r [8];
  always_ff @(posedge clk) if (we && wa != 0) r[wa] <= wd;
  assign rd0 = ra0 == 0 ? 16'h0 : r[ra0];
  assign rd1 = ra1 == 0 ? 16'h0 : r[ra1];
endmodule

module tb;
  logic        clk, we, rwe;
  logic [3:0]  be, addr;
  logic [31:0] wdata, rdata;
  logic [2:0]  wa, ra0, ra1;
  logic [15:0] wd, rd0, rd1;
  logic [7:0]  rom [0:15];

  ram     u_ram (.clk, .we, .be, .addr, .wdata, .rdata);
  regfile u_rf  (.clk, .we(rwe), .wa, .ra0, .ra1, .wd, .rd0, .rd1);

  initial begin
    clk <= 0;
  end
  always #5 clk = ~clk;

  initial begin
    $readmemh("rom.hex", rom, 2, 9);
    for (int i = 0; i < 16; i++) $display("rom[%0d] = %h", i, rom[i]);
    we = 0; rwe = 0; be = 4'hf; addr = 0; wdata = 0; wa = 0; ra0 = 0; ra1 = 0; wd = 0;
    @(negedge clk);
    // Fill four words, then overwrite byte lanes of two of them.
    for (int i = 0; i < 4; i++) begin
      we = 1; addr = 4'(i); wdata = 32'h1111_1111 * (i + 1);
      @(negedge clk) $display("write %0d: read back old %h", i, rdata);
    end
    we = 1; be = 4'b0101; addr = 1; wdata = 32'hAABB_CCDD;
    @(negedge clk);
    be = 4'b1000; addr = 3; wdata = 32'hEE00_0000;
    @(negedge clk);
    we = 0; be = 4'hf;
    for (int i = 0; i < 6; i++) begin
      addr = 4'(i);
      @(negedge clk) $display("read %0d: %h", i, rdata);
    end
    // The register file: register 0 stays zero, both ports read the same cycle's state.
    for (int i = 0; i < 8; i++) begin
      rwe = 1; wa = 3'(i); wd = 16'(16'h1001 * i);
      @(negedge clk);
    end
    rwe = 0;
    for (int i = 0; i < 8; i++) begin
      ra0 = 3'(i); ra1 = 3'(7 - i);
      #1 $display("r%0d=%h r%0d=%h", ra0, rd0, ra1, rd1);
    end
    $finish;
  end
endmodule
