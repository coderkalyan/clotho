// Non-random members count too. The random member differs from each, and two of them that are
// equal make the group infeasible, whether or not a member is random (18.5.4, 18.11.1).
module t;
  class C;
    rand bit [1:0] a;
    bit [1:0] s[2];
    constraint u { unique {a, s}; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    c.s[0] = 1;
    c.s[1] = 2;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.a] = 1;
    end
    $display("failed: %0d", failed);
    $write("a:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");

    c.a = 3;
    $display("check, all different: %0d", c.randomize(null));
    c.a = 2;
    $display("check, a equal to s[1]: %0d", c.randomize(null));

    c.s[1] = 1;
    $display("s[0] equal to s[1]: %0d", c.randomize());
  end
endmodule
