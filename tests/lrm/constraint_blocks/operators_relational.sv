// The relational operators over 2-bit operands (11.4.4). a <= b and b <= 1 hold for (0,0), (0,1)
// and (1,1). a >= b with a == 1 holds for (1,0) and (1,1).
module t;
  class Le;
    rand bit [1:0] a, b;
    constraint c { a <= b; b <= 2'd1; }
  endclass

  class Ge;
    rand bit [1:0] a, b;
    constraint c { a >= b; a == 2'd1; }
  endclass

  initial begin
    Le l = new;
    Ge g = new;
    bit seen_l[4][4];
    bit seen_g[4][4];
    repeat (1000) begin
      if (l.randomize()) seen_l[l.a][l.b] = 1;
      if (g.randomize()) seen_g[g.a][g.b] = 1;
    end
    $write("le:");
    foreach (seen_l[i, j]) if (seen_l[i][j]) $write(" %0d%0d", i, j);
    $write("\n");
    $write("ge:");
    foreach (seen_g[i, j]) if (seen_g[i][j]) $write(" %0d%0d", i, j);
    $write("\n");
  end
endmodule
