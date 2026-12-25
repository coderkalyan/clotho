// 12.7.3: the inner loop covers the row found by the outer key, which is not
// the row's position.
module t;
  int m [string][$];

  initial begin
    m["b"] = '{5};
    m["a"] = '{6, 7};
    foreach (m[k, i]) $display("%s %0d %0d", k, i, m[k][i]);
  end
endmodule
