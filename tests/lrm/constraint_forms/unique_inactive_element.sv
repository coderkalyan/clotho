// A single element of an array can be inactive. As a member of a unique group it keeps its
// value, and the active elements differ from it (18.5.4, 18.8).
module t;
  class C;
    rand bit [1:0] a[3];
    constraint u { unique {a}; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    c.a[1].rand_mode(0);
    c.a[1] = 2;
    repeat (500) begin
      if (c.randomize() != 1 || c.a[1] != 2 || c.a[0] == c.a[2]) failed = 1;
      seen[c.a[0]] = 1;
    end
    $display("failed: %0d", failed);
    $write("a[0]:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
