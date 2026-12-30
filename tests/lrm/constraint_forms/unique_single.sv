// A unique group of one member has no effect and is no contradiction (18.5.4).
module t;
  class C;
    rand bit [1:0] a, one[1];
    constraint u { unique {a}; unique {one}; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.a] = 1;
    end
    $display("failed: %0d", failed);
    $write("a:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
