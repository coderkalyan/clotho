// A soft dist whose weights are all 0 allows no value. It is discarded, and x is free (18.5.13,
// 18.5.3; question 4 of dist-details).
module t;
  class C;
    rand bit [1:0] x;
    int w;
    constraint c { soft x dist {0 := w, 1 := w}; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    c.w = 0;
    repeat (1000)
      if (c.randomize() == 1) seen[c.x] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
