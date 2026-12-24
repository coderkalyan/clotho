`timescale 1ns/1ns
// An input with skew #0 is sampled in the Observed region, after the NBA updates. A parameter
// equal to 0 and a time literal that rounds to 0 are the same skew.
module top;
  parameter int P = 0;

  bit clk = 0;
  int v = 1;

  clocking cb @(posedge clk);
    input #0 v;
    input #P param = v;
    input #0.4ns literal = v;
  endclocking

  initial begin
    #10 clk = 1;
    v <= 2;
  end

  initial begin
    @(cb);
    $display("#0: %0d", cb.v);
    $display("parameter: %0d", cb.param);
    $display("time literal: %0d", cb.literal);
  end
endmodule
