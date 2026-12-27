// Concatenation (11.4.12). {a, b} == 4'd9 with 2-bit a and b holds for a = 2 (10) and b = 1 (01).
// {a, 1'b0} == 3'b100 holds for a = 2 (10).
module t;
  class Pair;
    rand bit [1:0] a, b;
    constraint c { {a, b} == 4'd9; }
  endclass

  class Shifted;
    rand bit [1:0] a;
    constraint c { {a, 1'b0} == 3'b100; }
  endclass

  initial begin
    Pair p = new;
    Shifted q = new;
    bit s[4][4];
    bit t[4];
    repeat (1000) begin
      if (p.randomize()) s[p.a][p.b] = 1;
      if (q.randomize()) t[q.a] = 1;
    end
    $write("pair:");
    foreach (s[i, j]) if (s[i][j]) $write(" %0d%0d", i, j);
    $write("\nshifted:");
    foreach (t[i]) if (t[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
