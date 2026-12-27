// `this.x` in a constraint is the object's own variable, also when the constraint is in a base
// class (18.5). The base constrains x < 5, and the derived class has y == x + 1 and y != 3. The
// solutions are x in {0, 1, 3, 4}: x == 2 would make y == 3, which is excluded, and x >= 5 is
// excluded by the base.
module t;
  class B;
    rand bit [3:0] x;
    constraint lo { this.x < 5; }
  endclass

  class D extends B;
    rand bit [3:0] y;
    int s = 3;
    constraint k { this.y == this.x + 1; this.y != s; }
  endclass

  D d;
  bit failed;
  bit seen[16];

  initial begin
    d = new;
    repeat (300) begin
      if (d.randomize() != 1 || d.x >= 5 || d.y != d.x + 1 || d.y == 3) failed = 1;
      seen[d.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("seen:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
