// The exponent is self-determined, so a signed one stays negative beside an unsigned base
// (11.4.3, 11.8.1).
module t;
  class C;
    rand bit [3:0] b, y;
    rand bit signed [2:0] e;
    constraint operands { b inside {1, 3}; e inside {-1, 1}; }
    constraint p { y == b ** e; }
  endclass

  C c;
  bit seen[16][8][16];
  bit failed;

  initial begin
    c = new;
    repeat (300) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.b][c.e + 4][c.y] = 1;
    end
    $display("failed: %0d", failed);
    foreach (seen[i, j, k]) if (seen[i][j][k]) $display("%0d ** %0d: %0d", i, j - 4, k);
  end
endmodule
