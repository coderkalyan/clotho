// With a random center and percentage, the tolerance is truncated toward zero for each
// combination: 2.5 to 2, 1.75 to 1 and 3.5 to 3 (11.4.13).
module t;
  class C;
    rand int x, a, b;
    constraint operands { a inside {-10, 7}; b inside {25, 50}; }
    constraint c { x inside {[a +%- b]}; }
  endclass

  C c;
  bit seen[2][2][64];
  bit failed;

  initial begin
    c = new;
    repeat (2000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x < -32 || c.x > 31) failed = 1;
      else seen[c.a == 7][c.b == 50][c.x + 32] = 1;
    end
    $display("failed: %0d", failed);
    for (int i = 0; i < 2; i++)
      for (int j = 0; j < 2; j++) begin
        $write("%0d within %0d percent:", i == 1 ? 7 : -10, j == 1 ? 50 : 25);
        for (int k = 0; k < 64; k++) if (seen[i][j][k]) $write(" %0d", k - 32);
        $write("\n");
      end
  end
endmodule
