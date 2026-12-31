// The else of a true guard inside a random condition is removed. The division by 0 in the weight of
// its dist is then no error, and the first branch applies (18.5.3, 18.5.6, 18.5.12, 11.4.3).
module t;
  class C;
    rand bit g, x, y;
    int n;
    constraint c {
      if (g) {
        if (n == 0) y == 1;
        else x dist {1 := 6 / n};
      }
    }
  endclass

  C c;

  // The number printed is 2 * y + x. Each combination that is possible has probability 1/6.
  function automatic void check(C h, int n);
    bit seen[2][4];
    bit failed;
    h.n = n;
    repeat (500)
      if (h.randomize() == 1) seen[h.g][{h.y, h.x}] = 1;
      else failed = 1;
    if (failed) $display("n=%0d: a call failed", n);
    for (int i = 0; i < 2; i++) begin
      $write("n=%0d: g=%0d yx:", n, i);
      for (int j = 0; j < 4; j++) if (seen[i][j]) $write(" %0d", j);
      $write("\n");
    end
  endfunction

  initial begin
    c = new;
    check(c, 0);
    check(c, 2);
  end
endmodule
