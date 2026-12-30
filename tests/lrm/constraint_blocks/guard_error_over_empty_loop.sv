// The guard of a loop is evaluated even if the loop has no iterations, so the
// null handle makes randomize() fail.
module top;
  class Item;
    int v;
  endclass

  class C;
    rand bit [2:0] x;
    Item h;
    int q[$];
    constraint c { (h.v == 1) -> foreach (q[i]) x != q[i]; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.x = 5;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.x != 5) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
