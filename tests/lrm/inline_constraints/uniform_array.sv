// All combinations of elements that satisfy the class and the block are equally probable
// (18.5.9, 18.7).
module t;
  class C;
    rand bit [1:0] a[3];
    constraint order { foreach (a[i]) if (i > 0) a[i] >= a[i - 1]; }
  endclass

  C c;
  int ret;
  int count[4][4][4];
  bit ok;

  // The 10 solutions are the ascending triples of the values 0, 2 and 3. Each is expected
  // 1000 times. By the Chernoff bound the probability that any count is outside 800 to 1200
  // is below 1e-7.
  initial begin
    c = new;
    ok = 1;
    repeat (10000) begin
      ret = c.randomize() with { foreach (a[i]) a[i] != 1; };
      if (ret != 1) ok = 0;
      count[c.a[0]][c.a[1]][c.a[2]]++;
    end
    foreach (count[i, j, k])
      if (i == 1 || j == 1 || k == 1 || i > j || j > k) begin
        if (count[i][j][k] != 0) ok = 0;
      end
      else if (count[i][j][k] < 800 || count[i][j][k] > 1200) ok = 0;
    if (ok) $display("uniform: ok");
    else $display("uniform: wrong");
  end
endmodule
