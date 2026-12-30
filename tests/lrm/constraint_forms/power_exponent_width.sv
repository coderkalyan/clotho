// The exponent is self-determined, so a 32-bit one does not widen the result. In 4 bits, the
// square of 5 is 25 modulo 16, and the square of 7 is 49 modulo 16 (11.4.3, 11.6.1).
module t;
  class C;
    rand bit [3:0] b, y;
    constraint base { b inside {5, 7}; }
    constraint p { y == b ** 2; }
  endclass

  C c;
  bit seen[16][16];
  bit failed;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.b][c.y] = 1;
    end
    $display("failed: %0d", failed);
    foreach (seen[i, j]) if (seen[i][j]) $display("%0d ** 2: %0d", i, j);
  end
endmodule
