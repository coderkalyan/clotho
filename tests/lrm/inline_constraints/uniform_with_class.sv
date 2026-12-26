// All combinations of values that satisfy both the class and the inline block are equally
// probable (18.5.9, 18.7).
module t;
  class C;
    rand bit [1:0] a, b;
    constraint order { a <= b; }
  endclass

  C c;
  int ret;
  int count[4][4];
  bit ok;

  // The 7 solutions are 01, 11, 12, 13, 22, 23 and 33. Each is expected 1000 times. By the
  // Chernoff bound the probability that any count is outside 800 to 1200 is below 1e-7.
  initial begin
    c = new;
    ok = 1;
    repeat (7000) begin
      ret = c.randomize() with { (a == 0) -> (b == 1); };
      if (ret != 1) ok = 0;
      count[c.a][c.b]++;
    end
    foreach (count[i, j])
      if (i > j || (i == 0 && j != 1)) begin
        if (count[i][j] != 0) ok = 0;
      end
      else if (count[i][j] < 800 || count[i][j] > 1200) ok = 0;
    if (ok) $display("uniform: ok");
    else $display("uniform: wrong");
  end
endmodule
