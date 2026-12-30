// Comparison with an unsigned variable makes the base unsigned before the power is computed,
// so -1 in 4 bits is 15, and 15 to the power -1 is 0 (11.8.1, 11.8.2, Table 11-4).
module t;
  class C;
    rand bit signed [3:0] b, e;
    rand bit [3:0] y;
    constraint operands { b == -1; e inside {-1, 1}; }
    constraint p { y == b ** e; }
  endclass

  C c;
  bit seen[16][16];
  bit failed;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.e + 8][c.y] = 1;
    end
    $display("failed: %0d", failed);
    foreach (seen[i, j]) if (seen[i][j]) $display("exponent %0d: %0d", i - 8, j);
  end
endmodule
