// 16.12.17: prop_weak_until requires p up to, but not including, the first tick
// where q holds; there the recursion ends and the attempt passes.
module top;
  bit clk;
  logic p, q;
  int t;
  bit [0:6][3:0] n_pass, n_fail;

  bit [0:6] ps = 7'b1101101;
  bit [0:6] qs = 7'b0011000;

  property prop_weak_until(p, q);
    q or (p and (1'b1 |=> prop_weak_until(p, q)));
  endproperty

  a1: assert property (@(posedge clk) prop_weak_until(p, q))
    n_pass[t]++; else n_fail[t]++;

  initial begin
    for (t = 0; t < 7; t++) begin
      p = ps[t];
      q = qs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("pass %h fail %h", n_pass, n_fail);
  end
endmodule
