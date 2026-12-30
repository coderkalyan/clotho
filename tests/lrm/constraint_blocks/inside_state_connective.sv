// A set with a connective and no random variable is an operator of the constraint, not an input: the
// conditional that gives its value is a node of the model (LRM 18.5.12). Here the value is 3 when k
// is set, so the set holds and x is 2.
module t;
  class C;
    rand bit [3:0] x;
    bit k = 1;
    constraint c { (k ? 3 : 5) inside {3}; x == 2; }
  endclass

  C c;
  bit failed;
  bit seen[16];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
