// A random condition does not remove the error of a null element read in the
// body; m = 0 does not avoid it.
module top;
  class Item;
    int v;
    function new(int v);
      this.v = v;
    endfunction
  endclass

  class C;
    rand bit m;
    rand bit [2:0] x;
    Item h[2];
    constraint c { foreach (h[i]) m -> x != h[i].v; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.h[0] = new(2);
    c.m = 1;
    c.x = 5;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.m != 1 || c.x != 5) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
