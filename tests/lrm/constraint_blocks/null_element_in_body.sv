// An unguarded null element is an evaluation error: randomize() fails and x
// keeps its value.
module top;
  class Item;
    int v;
  endclass

  class C;
    rand bit [2:0] x;
    Item h[2];
    constraint c { foreach (h[i]) x != h[i].v; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.h[0] = new;
    c.x = 5;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.x != 5) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
