// A soft constraint holds if the hard ones allow it. Otherwise it is discarded and has no effect.
// The hard constraints are never discarded (18.5.13).
module t;
  class C;
    rand bit [2:0] x;
    int lim;
    constraint c { soft x == 3; x < lim; }
  endclass

  C c;

  function automatic void show(string name, C h);
    bit seen[8];
    bit failed;
    repeat (1000)
      if (h.randomize() == 1) seen[h.x] = 1;
      else failed = 1;
    $write("%s:", name);
    if (failed) $write(" failed");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endfunction

  initial begin
    c = new;
    c.lim = 8;
    show("kept", c);
    c.lim = 3;
    show("discarded", c);
    c.lim = 0;
    show("no solution", c);
  end
endmodule
