// 12.7.3, 7.8.4: an associative array is iterated over its entries only, in the
// order of its index type.
module t;
  int m [int];

  initial begin
    m[5] = 50;
    m[-2] = 20;
    m[3] = 30;
    foreach (m[k]) $display("%0d %0d", k, m[k]);
  end
endmodule
