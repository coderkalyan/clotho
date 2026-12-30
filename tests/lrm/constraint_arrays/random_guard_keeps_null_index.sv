// A random condition does not remove the error of an index read through a null
// handle in the constraint it implies: m = 0 does not avoid it. The variables
// keep their values.
module top;
  class Cfg;
    int k;
  endclass

  class C;
    rand bit m;
    rand bit [1:0] a[2];
    Cfg h;
    constraint c { m -> a[h.k] == 1; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.m = 1;
    c.a = '{2, 3};
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.m != 1 || c.a[0] != 2 || c.a[1] != 3) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
