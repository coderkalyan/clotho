// 16.12: a property with a disable iff may be the whole body of another. Its
// condition, passed on through the formals of both, still uses the current
// value of rst, which changes together with clk.
module top;
  bit clk;
  bit rst;
  logic a = 0;
  int t;
  bit [0:3] fail;

  bit [0:3] rsts = 4'b0110;

  property guarded(x, r);
    disable iff (r) x;
  endproperty

  property through(x, r);
    guarded(x, r);
  endproperty

  a1: assert property (@(posedge clk) through(a, rst)) else fail[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      #5 clk = 1;
      rst = rsts[t];
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
