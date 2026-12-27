// A prototype of the implicit form without an external block is an empty constraint, which
// has no effect (18.5.1).
module t;
  class C;
    rand bit [1:0] x;
    constraint proto;
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
