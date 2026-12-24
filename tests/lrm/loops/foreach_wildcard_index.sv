// 7.8.1: an associative array with a wildcard index type cannot be iterated.
module t;
  int m [*];

  initial begin
    m[5] = 50;
    foreach (m[k]) $display("%0d", m[k]);
  end
endmodule
