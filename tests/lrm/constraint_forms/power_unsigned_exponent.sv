// The exponent is self-determined, so an unsigned one is never negative, and it does not make
// the result unsigned. The base is sign-extended to the width of y (11.4.3, 11.8.1).
module t;
  class C;
    rand bit signed [3:0] b;
    rand bit [2:0] e;
    rand bit signed [7:0] y;
    constraint operands { b == -2; e inside {1, 7}; }
    constraint p { y == b ** e; }
  endclass

  C c;
  bit seen[8][256];
  bit failed;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.e][c.y + 128] = 1;
    end
    $display("failed: %0d", failed);
    foreach (seen[i, j]) if (seen[i][j]) $display("-2 ** %0d: %0d", i, j - 128);
  end
endmodule
