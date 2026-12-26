// A disable soft in a disabled block discards nothing (18.5.13.2, 18.9).
module t;
  class C;
    rand bit [1:0] x;
    constraint value { soft x == 1; }
    constraint free { disable soft x; }
  endclass

  C c;

  function automatic void show(string name, C h);
    bit seen[4];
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
    show("enabled", c);
    c.free.constraint_mode(0);
    show("disabled", c);
  end
endmodule
