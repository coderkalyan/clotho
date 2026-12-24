// 16.8 by 16.12: actuals are bound by name, in any order, or by position and
// then by name.
module top;
  bit clk;
  logic [3:0] v;
  int t;
  bit [0:3] fail_named, fail_mixed;

  bit [0:3][3:0] vs = 16'h1593;

  property between(lo, val, hi);
    lo < val && val < hi;
  endproperty

  a1: assert property (@(posedge clk) between(.hi(8), .lo(2), .val(v)))
    else fail_named[t] = 1;
  a2: assert property (@(posedge clk) between(2, .hi(8), .val(v)))
    else fail_mixed[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      v = vs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("named fail %b", fail_named);
    $display("mixed fail %b", fail_mixed);
  end
endmodule
