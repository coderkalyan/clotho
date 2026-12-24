// 16.12.17, Restriction 2: a property that is not recursive may put disable iff
// around a recursive one. Here rst ends the attempt from tick 0.
module top;
  bit clk;
  logic go, ok, rst;
  int t;
  bit [0:7] fail;

  bit [0:7] gos  = 8'b10000100;
  bit [0:7] oks  = 8'b11100110;
  bit [0:7] rsts = 8'b00100000;

  property prop_always(p);
    p and (1'b1 |=> prop_always(p));
  endproperty

  property always_from_go(p);
    disable iff (rst) go |-> prop_always(p);
  endproperty

  a1: assert property (@(posedge clk) always_from_go(ok)) else fail[t] = 1;

  initial begin
    for (t = 0; t < 8; t++) begin
      go = gos[t];
      ok = oks[t];
      rst = rsts[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
