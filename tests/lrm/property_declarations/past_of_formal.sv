// 16.9.3, F.4.1.1: a sampled value function of a formal applies to the whole
// actual: p + q is 1, 2, 3, 5, and shall grow by 1 from its value before.
module top;
  bit clk;
  int p, q;
  int t;
  bit [0:3] fail;

  bit [0:3][3:0] ps = 16'h1133;
  bit [0:3][3:0] qs = 16'h0102;

  property grew(x);
    x == $past(x) + 1;
  endproperty

  a1: assert property (@(posedge clk) grew(p + q)) else fail[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      p = ps[t];
      q = qs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
