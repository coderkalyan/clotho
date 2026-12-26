// An inactive member of a unique group keeps its value, and the others differ from it
// (18.5.4, 18.8).
module t;
  class C;
    rand bit [1:0] a, k;
    constraint u { unique {a, k}; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    c.k.rand_mode(0);
    c.k = 2;
    repeat (1000) begin
      if (c.randomize() != 1 || c.k != 2) failed = 1;
      seen[c.a] = 1;
    end
    $display("failed: %0d", failed);
    $write("a:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
