// 7.9.11, 7.8.7: a default on a wildcard array and on real elements.
module top;
  int w[*] = '{default: 4};
  real r[int] = '{default: 2.5};
  initial begin
    $display("wildcard %0d", w[1]);
    w[2]++;
    $display("wildcard ++ %0d num %0d", w[2], w.num());
    $display("real %.1f", r[1]);
    r[2] += 1.0;
    $display("real += %.1f num %0d", r[2], r.num());
  end
endmodule
