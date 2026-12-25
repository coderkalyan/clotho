// 12.7.3: each loop variable has the index type of its own dimension.
module t;
  int m [2][string];

  initial begin
    m[0]["x"] = 1;
    m[1]["y"] = 2;
    m[1]["b"] = 3;
    foreach (m[i, k]) $display("%0d %s %0d", i, k, m[i][k]);
  end
endmodule
