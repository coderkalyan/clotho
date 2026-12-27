// The implication operator in a constraint expression (18.5.5). ((a == 1) -> (b == 2)) holds unless
// a is 1 and b is not 2. With the conjunct a == 1 added, the only solution is (1, 2).
module t;
  class Imp;
    rand bit [1:0] a, b;
    constraint c { ((a == 2'd1) -> (b == 2'd2)) && a == 2'd1; }
  endclass

  initial begin
    Imp m = new;
    bit s[4][4];
    repeat (1000) begin
      if (m.randomize()) s[m.a][m.b] = 1;
    end
    $write("implies:");
    foreach (s[i, j]) if (s[i][j]) $write(" %0d%0d", i, j);
    $write("\n");
  end
endmodule
