// An unguarded x value is an error: randomize() fails and x keeps its value.
// The iteration after it has no error.
module top;
  class C;
    rand bit [2:0] x;
    logic [2:0] q[$] = {3'd3, 3'bxxx, 3'd4};
    constraint c { foreach (q[i]) x != q[i]; }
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
