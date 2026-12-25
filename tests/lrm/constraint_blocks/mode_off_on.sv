// A constraint is initially active. While it is inactive randomize() ignores it, and it
// applies again once it is turned on (18.9).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { x == 1; }
  endclass

  C c;

  function automatic void show(string name, C h);
    bit seen[4];
    repeat (1000) if (h.randomize() == 1) seen[h.x] = 1;
    $write("%s mode %0d x:", name, h.c.constraint_mode());
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endfunction

  initial begin
    c = new;
    show("initially:", c);
    c.c.constraint_mode(0);
    show("off:", c);
    c.c.constraint_mode(1);
    show("on:", c);
  end
endmodule
