// FALSE || ERROR is ERROR, so the call fails.
module top;
  class Item;
    bit en;
    function new(bit en);
      this.en = en;
    endfunction
  endclass

  class C;
    rand bit [2:0] x;
    bit force_all = 0;
    Item h[2];
    constraint c { foreach (h[i]) (force_all || h[i].en) -> x != i; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.h[0] = new(1);
    c.x = 5;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.x != 5) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
