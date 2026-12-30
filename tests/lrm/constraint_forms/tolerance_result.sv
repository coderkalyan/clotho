// An inside expression with a tolerance range is an operand like any other. Its result is 0
// for the values outside the range (11.4.13).
module t;
  class C;
    rand bit s;
    rand bit [2:0] x;
    constraint c { s == (x inside {[3 +/- 1]}); }
  endclass

  C c;
  bit seen[2][8];
  bit failed;

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.s][c.x] = 1;
    end
    $display("failed: %0d", failed);
    for (int s = 0; s < 2; s++) begin
      $write("result %0d:", s);
      for (int i = 0; i < 8; i++) if (seen[s][i]) $write(" %0d", i);
      $write("\n");
    end
  end
endmodule
