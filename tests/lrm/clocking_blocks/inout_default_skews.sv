`timescale 1ns/1ns
// Both signals are inputs and outputs. The inout takes both default skews; "input output #2"
// takes the default for the input and has its own skew for the output.
module top;
  bit clk = 0;
  int a = 0;
  int b = 0;

  clocking cb @(posedge clk);
    default input #4 output #3;
    inout a;
    input output #2 b;
  endclocking

  initial repeat (10) #1 begin
    a++; b++;
  end

  initial #10 clk = 1;

  initial begin
    @(cb);
    $display("a sampled %0d", cb.a);
    $display("b sampled %0d", cb.b);
    cb.a <= 100;
    cb.b <= 100;
  end

  always @(a) if (a == 100) $display("a driven at %0d", $time);
  always @(b) if (b == 100) $display("b driven at %0d", $time);
endmodule
