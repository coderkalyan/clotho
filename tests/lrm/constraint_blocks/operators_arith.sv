// Binary and unary minus over 2-bit operands (11.4.3). The operands of the 2-bit comparison are 2
// bits wide, so a - b is taken modulo 4 (11.6). a - b == 1 holds for (a, b) = (0, 3), (1, 0),
// (2, 1) and (3, 2). -a == 1 holds for a == 3, since -3 is 1 in 2 bits.
module t;
  class Sub;
    rand bit [1:0] a, b;
    constraint c { a - b == 2'd1; }
  endclass

  class Neg;
    rand bit [1:0] a;
    constraint c { -a == 2'd1; }
  endclass

  initial begin
    Sub s = new;
    Neg n = new;
    bit seen[4][4];
    bit seen_n[4];
    repeat (1000) begin
      if (s.randomize()) seen[s.a][s.b] = 1;
      if (n.randomize()) seen_n[n.a] = 1;
    end
    $write("minus:");
    foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
    $write("\n");
    $write("negate:");
    foreach (seen_n[i]) if (seen_n[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
