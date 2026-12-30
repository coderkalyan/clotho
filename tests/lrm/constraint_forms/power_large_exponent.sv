// Every bit of the exponent counts, and the result is exact modulo the width of the
// expression. In 8 bits, 3 ** 64 is 1, so 3 ** 100 is 3 ** 36 and 3 ** 255 is 3 ** 63
// (11.4.3, 11.6.1).
module t;
  class C;
    rand bit [7:0] e, y;
    constraint exponent { e inside {100, 255}; }
    constraint p { y == 8'd3 ** e; }
  endclass

  C c;
  bit seen[256][256];
  bit failed;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.e][c.y] = 1;
    end
    $display("failed: %0d", failed);
    foreach (seen[i, j]) if (seen[i][j]) $display("3 ** %0d: %0d", i, j);
  end
endmodule
