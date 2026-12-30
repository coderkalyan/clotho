// A tolerance range under a random guard restricts the value and the center only where the
// guard is true. Where it is false every pair is legal, including those whose center makes a
// bound wrap (18.5.5, 11.4.13).
module t;
  class C;
    rand bit s;
    rand bit [2:0] x, a;
    constraint c { s -> x inside {[a +/- 1]}; }
  endclass

  C c;
  bit seen[2][8][8];
  bit failed;

  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.s][c.a][c.x] = 1;
    end
    $display("failed: %0d", failed);
    for (int s = 0; s < 2; s++)
      for (int a = 0; a < 8; a++) begin
        $write("s=%0d a=%0d x:", s, a);
        for (int i = 0; i < 8; i++) if (seen[s][a][i]) $write(" %0d", i);
        $write("\n");
      end
  end
endmodule
