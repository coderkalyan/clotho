// Turning a static constraint off in one object turns it off in every object, including
// those created later (18.5.10).
module t;
  class C;
    rand bit [1:0] x;
    static constraint c { x == 1; }
  endclass

  C a, b, later;

  function automatic void show(string name, C h);
    bit seen[4];
    repeat (1000) if (h.randomize() == 1) seen[h.x] = 1;
    $write("%s mode %0d x:", name, h.c.constraint_mode());
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endfunction

  initial begin
    a = new;
    b = new;
    show("before:", b);
    a.c.constraint_mode(0);
    later = new;
    show("existing:", b);
    show("later:", later);
  end
endmodule
