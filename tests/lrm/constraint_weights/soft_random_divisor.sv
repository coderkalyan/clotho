// A soft constraint that divides by a random variable is discarded if a hard constraint makes the
// divisor 0: no solution satisfies both. The call succeeds, and a is free (18.5.13, 18.3, 11.4.3;
// question 2 of soft-eval-error).
module t;
  class C;
    rand bit [1:0] a, b;
    constraint c { soft a / b == 1; b == 0; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000)
      if (c.randomize() == 1) seen[c.a] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    $write("a:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
