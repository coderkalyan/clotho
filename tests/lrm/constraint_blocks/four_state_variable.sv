// A 4-state random variable that is x before the call is solved like any other, and gets a
// 2-state value (18.3).
module t;
  class C;
    rand logic [2:0] a;
    constraint c { a > 5; }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      c.a = 'x;
      if (c.randomize() != 1 || $isunknown(c.a)) failed = 1;
      else seen[c.a] = 1;
    end
    $display("failed: %0d", failed);
    $write("a:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
