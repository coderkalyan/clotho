`timescale 1ns/1ps

// A synchronous counter with reset and enable, and a testbench that prints its
// value in several formats, including before reset, while it is x.
module counter #(parameter int WIDTH = 4) (
  input  logic             clk,
  input  logic             rst,
  input  logic             en,
  output logic [WIDTH-1:0] count,
  output logic             wrap
);
  always_ff @(posedge clk) begin
    if (rst) count <= '0;
    else if (en) count <= count + 1'b1;
  end
  assign wrap = en && count == {WIDTH{1'b1}};
endmodule

module tb;
  logic       clk = 0;
  logic       rst = 0;
  logic       en  = 0;
  logic [3:0] count;
  logic       wrap;

  counter dut (.*);

  always #5 clk = ~clk;

  always @(negedge clk)
    $display("%0t: count=%b (%0d, 'h%h) wrap=%b", $time, count, count, count, wrap);

  initial begin
    $dumpfile("counter.vcd");
    $dumpvars(0);
    #12 rst = 1;
    #10 rst = 0;
    en = 1;
    #170 en = 0;
    #20 $finish;
  end
endmodule
