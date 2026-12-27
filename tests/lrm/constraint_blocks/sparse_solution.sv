// A solution is found if one exists, even with 4 solutions in 2**64 combinations (18.3).
module t;
  class C;
    rand bit [31:0] a, b;
    constraint c { a + b == 32'd7; a < 32'd4; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1 || c.a > 3 || c.b != 7 - c.a) failed = 1;
      else seen[c.a] = 1;
    end
    $display("failed: %0d", failed);
    $write("a:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
