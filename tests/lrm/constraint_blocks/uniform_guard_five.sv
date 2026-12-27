// An implication whose guard is false restricts nothing, so the 5 solutions of s -> d == 0 are
// equally probable, not 1 in 2 for s (18.5.5, 18.5.9).
module t;
  class C;
    rand bit s;
    rand bit [1:0] d;
    constraint c { s -> d == 0; }
  endclass

  C c;
  int count[2][4];
  bit ok;

  // Each of the 5 solutions is expected 1000 times. By the Chernoff bound the probability
  // that any count is outside 800 to 1200 is below 1e-6.
  initial begin
    c = new;
    ok = 1;
    repeat (5000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.s][c.d]++;
    end
    foreach (count[i, j])
      if (i == 0 || j == 0) begin
        if (count[i][j] < 800 || count[i][j] > 1200) ok = 0;
      end
      else if (count[i][j] != 0) ok = 0;
    if (ok) $display("uniform: ok");
    else $display("uniform: wrong");
  end
endmodule
