`timescale 1ns/1ns
// A clockvar with no value recorded for it has the default sampled value of its signal: the
// declared initial value, or else the default of the type, which is x for a logic net. This
// holds before the first clocking event, for a skew that reaches before time 0, and for an
// edge skew whose edge has not occurred.
module top;
  bit clk = 0;
  logic [3:0] a = 5;
  logic [3:0] b;
  wire [3:0] w;

  assign w = 4'd9;

  clocking cb @(posedge clk);
    input a, b, w;
    input #8 early = a;
    input #5 start = a;
    input negedge fall = a;
  endclocking

  initial begin
    a = 7;
    b = 3;
  end

  initial begin
    #1;
    $display("unsampled, initializer: %b", cb.a);
    $display("unsampled, no initializer: %b", cb.b);
    $display("unsampled, net: %b", cb.w);
    #4 clk = 1;
    #1;
    $display("skew before time 0: %b", cb.early);
    $display("skew to time 0: %b", cb.start);
    $display("no edge yet: %b", cb.fall);
  end
endmodule
