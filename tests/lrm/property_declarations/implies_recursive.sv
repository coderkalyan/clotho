// 16.12.17, F.3.4.3.2: a recursive property may be the right operand of implies,
// which is not under a "not". Only the attempt from tick 0 has b true.
module top;
  bit clk;
  logic a, b;
  int t;
  bit [0:3] fail;

  bit [0:3] as = 4'b1101;
  bit [0:3] bs = 4'b1000;

  property prop_always(p);
    p and (1'b1 |=> prop_always(p));
  endproperty

  a1: assert property (@(posedge clk) b implies prop_always(a))
    else fail[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      a = as[t];
      b = bs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
