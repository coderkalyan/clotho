// Without a guard, the member of a null element of a rand array is an evaluation
// error, and x keeps its value. If the member read as 0, or the iteration were
// dropped, the calls would succeed.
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
    constraint c { foreach (h[i]) x != h[i].v; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.h = new[2];
    c.h[1] = new(5);
    c.x = 5;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.x != 5 || c.h.size() != 2 || c.h[0] != null) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
