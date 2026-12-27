// A random condition does not remove the error of an array behind a null
// handle; m = 0 does not avoid it.
module top;
  class Cfg;
    int q[$];
  endclass

  class C;
    rand bit m;
    rand bit [2:0] x;
    Cfg cfg;
    constraint c { m -> foreach (cfg.q[i]) x != i; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.m = 1;
    c.x = 5;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.m != 1 || c.x != 5) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
