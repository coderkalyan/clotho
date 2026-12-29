// All combinations of values that satisfy an implication are equally probable, so a is 0 in
// 1 of 13 solutions, not in 1 of 4 (18.5.5, 18.5.9).
module t;
  class C;
    rand bit [1:0] a, b;
    constraint c { (a == 0) -> (b == 1); }
  endclass

  C c;
  int count[4][4];
  bit ok;

  // Each of the 13 solutions is expected 1000 times. By the Chernoff bound the probability
  // that any count is outside 800 to 1200 is below 1.1e-7.
  initial begin
    c = new;
    ok = 1;
    repeat (13000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.a][c.b]++;
    end
    foreach (count[i, j])
      if (i == 0 && j != 1) begin
        if (count[i][j] != 0) ok = 0;
      end
      else if (count[i][j] < 800 || count[i][j] > 1200) ok = 0;
    if (ok) $display("uniform: ok");
    else $display("uniform: wrong");
  end
endmodule
