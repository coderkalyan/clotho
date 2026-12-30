// The exponent keeps its own width where the result is narrower. In 4 bits, 2 ** 16 and
// 2 ** 17 are 0, whereas the low 4 bits of the exponents are 0 and 1 (11.4.3, 11.6.1).
module t;
  class C;
    rand bit [3:0] y;
    rand bit [7:0] e;
    constraint exponent { e inside {16, 17}; }
    constraint p { y == 4'd2 ** e; }
  endclass

  C c;
  bit seen[256][16];
  bit failed;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.e][c.y] = 1;
    end
    $display("failed: %0d", failed);
    foreach (seen[i, j]) if (seen[i][j]) $display("2 ** %0d: %0d", i, j);
  end
endmodule
