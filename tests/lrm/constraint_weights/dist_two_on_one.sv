// Two dist on one variable are two constraints: the variable is in both sets (18.5.3, 18.3).
module t;
  class C;
    rand bit [1:0] x;
    constraint first { x dist {0 := 1, 1 := 1, 2 := 1}; }
    constraint second { x dist {1 := 1, 2 := 1, 3 := 1}; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000)
      if (c.randomize() == 1) seen[c.x] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
