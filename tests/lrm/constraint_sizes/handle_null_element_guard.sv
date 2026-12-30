// A null element of a rand array of handles needs no randomization and stays null.
// The comparison with null is a guard, so the loop does not read its member.
module top;
  class Item;
    int v;
    function new(int v);
      this.v = v;
    endfunction
  endclass

  class C;
    rand Item h[];
    rand bit [2:0] x;
    constraint c { foreach (h[i]) if (h[i] != null) x != h[i].v; }
  endclass

  C c;
  bit [7:0] seen;
  int fails, changes;

  initial begin
    c = new;
    c.h = new[3];
    c.h[0] = new(2);
    c.h[2] = new(5);
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.h.size() != 3 || c.h[0] == null || c.h[1] != null || c.h[2] == null) changes++;
      seen[c.x] = 1;
    end
    $display("fails=%0d changes=%0d x=%b", fails, changes, seen);
  end
endmodule
