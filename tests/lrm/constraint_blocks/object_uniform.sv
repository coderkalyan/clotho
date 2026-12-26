// All combinations of values of the container and the contained object are equally probable, so x
// is 0 in 1 of 13 solutions, not in 1 of 4 (18.5.8, 18.5.9).
module t;
  class Inner;
    rand bit [1:0] v;
  endclass

  class Outer;
    rand Inner inner;
    rand bit [1:0] x;
    constraint c { (x == 0) -> (inner.v == 1); }
  endclass

  Outer o;
  int count[4][4];
  bit ok;

  // Each of the 13 solutions is expected 1000 times. By the Chernoff bound the probability that
  // any count is outside 800 to 1200 is below 1.1e-7.
  initial begin
    o = new;
    o.inner = new;
    ok = 1;
    repeat (13000) begin
      if (o.randomize() != 1) ok = 0;
      count[o.x][o.inner.v]++;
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
