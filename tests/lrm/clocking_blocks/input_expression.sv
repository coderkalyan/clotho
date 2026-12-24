`timescale 1ns/1ns
// An input may be any expression that an input port accepts. Each operand, also an index,
// has its value from the sampling time.
module top;
  bit clk = 0;
  int a = 1;
  int b = 2;
  int mem[2] = '{10, 20};
  int i = 0;
  logic [3:0] opcode = 4'b1010;
  logic [3:0] regA = 4'b0101;
  logic [3:0] regB = 4'b1101;

  clocking cb @(posedge clk);
    input #3 total = a + b;
    input #3 pick = mem[i];
    input instruction = { opcode, regA, regB[3:1] };
  endclocking

  initial begin
    #8 a = 10; mem[0] = 99;
    #1 b = 20; i = 1;
    #1 opcode = 0; regA = 0; regB = 0;
    clk = 1;
  end

  initial begin
    @(cb);
    $display("total %0d", cb.total);
    $display("pick %0d", cb.pick);
    $display("instruction %b", cb.instruction);
  end
endmodule
