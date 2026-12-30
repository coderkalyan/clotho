// The members of the objects in a rand queue of handles are not rand, so they are
// state. A loop, a constant index and a state index read them in each call. The
// handles do not change.
//   loop:  x differs from every v
//   first: x is above h[0].v = 1
//   kth:   x is below h[k].v + 2
module top;
  class Item;
    int v;
    function new(int v);
      this.v = v;
    endfunction
  endclass

  class C;
    int k;
    rand Item h[$];
    rand bit [2:0] x;
    constraint in_loop { foreach (h[i]) x != h[i].v; }
    constraint first { x > h[0].v; }
    constraint kth { x < h[k].v + 2; }
  endclass

  C c;
  Item items[4];
  bit [7:0] seen;
  int fails, changes;

  task run(int k);
    c.k = k;
    fails = 0;
    seen = 0;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      for (int i = 0; i < c.h.size(); i++) if (c.h[i] != items[i]) changes++;
      seen[c.x] = 1;
    end
    $display("k=%0d fails=%0d size=%0d changes=%0d x=%b", k, fails, c.h.size(), changes, seen);
  endtask

  initial begin
    c = new;
    items[0] = new(1);
    items[1] = new(3);
    items[2] = new(5);
    items[3] = new(4);
    for (int i = 0; i < 3; i++) c.h.push_back(items[i]);
    run(2);  // 2, 4, 6
    run(1);  // 2, 4
    c.h.push_back(items[3]);
    run(2);  // 2, 6
    items[1].v = 6;
    run(2);  // 2, 3
  end
endmodule
