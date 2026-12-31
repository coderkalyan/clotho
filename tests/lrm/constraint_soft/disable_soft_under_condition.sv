// In p -> soft q only q appears in the soft constraint. disable soft p leaves it, disable soft q
// discards it (18.5.13.2, the example with c_1).
module t;
  class P;
    rand bit p, q;
    constraint c_1 { p -> soft q; }
    constraint c_3 { disable soft p; }
  endclass

  class Q;
    rand bit p, q;
    constraint c_1 { p -> soft q; }
    constraint c_3 { disable soft q; }
  endclass

  P a;
  Q b;
  bit a_seen[2][2], b_seen[2][2];
  bit failed;

  initial begin
    a = new;
    b = new;
    repeat (1000) begin
      if (a.randomize() != 1) failed = 1;
      a_seen[a.p][a.q] = 1;
      if (b.randomize() != 1) failed = 1;
      b_seen[b.p][b.q] = 1;
    end
    if (failed) $display("a call failed");
    foreach (a_seen[i, j]) if (a_seen[i][j]) $display("disable soft p: p=%0d q=%0d", i, j);
    foreach (b_seen[i, j]) if (b_seen[i][j]) $display("disable soft q: p=%0d q=%0d", i, j);
  end
endmodule
