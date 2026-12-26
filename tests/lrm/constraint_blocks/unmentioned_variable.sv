// A random variable that no constraint mentions takes any value of its range (18.3).
module t;
  class C;
    rand bit [1:0] a, b;
    constraint c { a == 1; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1 || c.a != 1) failed = 1;
      seen[c.b] = 1;
    end
    $display("failed: %0d", failed);
    $write("b:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
