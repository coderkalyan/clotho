// A guard that evaluates to ERROR makes randomize() fail; it is not false.
module top;
  class Item;
    bit en;
  endclass

  class C;
    rand bit [2:0] x;
    Item h[2];
    constraint c { foreach (h[i]) h[i].en -> x != i; }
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
