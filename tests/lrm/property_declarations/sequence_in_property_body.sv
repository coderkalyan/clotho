// 16.12, F.4.1.1: formals of a property may be the actuals of a named sequence
// in its body, whose formals have the same names. This forbids b ##1 a.
module top;
  bit clk;
  logic a, b;
  int t;
  bit [0:4] fail;

  bit [0:4] as = 5'b10011;
  bit [0:4] bs = 5'b01100;

  sequence in_order(x, y);
    x ##1 y;
  endsequence

  property never_reversed(x, y);
    in_order(y, x) |-> 1'b0;
  endproperty

  a1: assert property (@(posedge clk) never_reversed(a, b)) else fail[t] = 1;

  initial begin
    for (t = 0; t < 5; t++) begin
      a = as[t];
      b = bs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
