// A queue behind a null handle is an evaluation error, not an empty queue.
module top;
  class Cfg;
    int q[$];
  endclass

  class C;
    rand bit [2:0] x;
    Cfg cfg;
    constraint c { foreach (cfg.q[i]) x != i; }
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
