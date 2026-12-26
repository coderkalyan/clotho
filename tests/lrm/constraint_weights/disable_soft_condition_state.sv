// A disable soft can be under a condition. If that is a false state condition, it discards nothing
// (18.5.13.2, 18.5.12).
module t;
  class C;
    rand bit [1:0] x;
    bit m;
    constraint c { soft x == 1; if (m) disable soft x; }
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
    c.m = 0;
    show("false", c);
    c.m = 1;
    show("true", c);
  end
endmodule
