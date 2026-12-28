// The block fixes the size of a queue and excludes some values. All combinations of elements
// that satisfy the class and the block are equally probable (18.4, 18.5.9, 18.7).
module t;
  class C;
    rand bit [1:0] q[$];
    constraint order { foreach (q[i]) if (i > 0) q[i] >= q[i - 1]; }
  endclass

  C c;
  int ret;
  int count[4][4];
  bit ok;

  // The 9 solutions are the ascending pairs except 0 0. Each is expected 1000 times. By the
  // Chernoff bound the probability that any count is outside 800 to 1200 is below 1e-7.
  initial begin
    c = new;
    ok = 1;
    repeat (9000) begin
      ret = c.randomize() with { q.size() == 2; q[1] != 0; };
      if (ret != 1 || c.q.size() != 2) ok = 0;
      else count[c.q[0]][c.q[1]]++;
    end
    foreach (count[i, j])
      if (i > j || j == 0) begin
        if (count[i][j] != 0) ok = 0;
      end
      else if (count[i][j] < 800 || count[i][j] > 1200) ok = 0;
    if (ok) $display("uniform: ok");
    else $display("uniform: wrong");
  end
endmodule
