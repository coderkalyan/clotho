// RANDOM && ERROR is ERROR, so the call fails; m = 0 does not avoid the error.
module top;
  class Item;
    bit en;
    function new(bit en);
      this.en = en;
    endfunction
  endclass

  class C;
    rand bit m;
    rand bit [2:0] x;
    Item h[2];
    constraint c { foreach (h[i]) (m && h[i].en) -> x != i; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.h[0] = new(1);
    c.m = 1;
    c.x = 5;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.m != 1 || c.x != 5) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
