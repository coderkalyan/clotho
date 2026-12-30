// With a random center and tolerance, the bounds are swapped for each negative tolerance, and
// no combination is excluded for its order (11.4.13).
module t;
  class C;
    rand bit signed [3:0] x, a, b;
    constraint operands { a inside {-2, 3}; b inside {-2, 1}; }
    constraint c { x inside {[a +/- b]}; }
  endclass

  C c;
  bit seen[16][16][16];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.a + 8][c.b + 8][c.x + 8] = 1;
    end
    $display("failed: %0d", failed);
    for (int a = -2; a <= 3; a += 5)
      for (int b = -2; b <= 1; b += 3) begin
        $write("%0d +/- %0d:", a, b);
        for (int i = 0; i < 16; i++) if (seen[a + 8][b + 8][i]) $write(" %0d", i - 8);
        $write("\n");
      end
  end
endmodule
