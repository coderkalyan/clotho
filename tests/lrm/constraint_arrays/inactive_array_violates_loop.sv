// A loop over an inactive array still has to hold for the current values. The
// call fails while a[1] is 3, and b keeps its value.
module top;
  class C;
    rand bit [1:0] a[3];
    rand bit [7:0] b;
    constraint c { foreach (a[i]) a[i] < 2; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.a.rand_mode(0);
    c.a = '{0, 3, 1};
    c.b = 77;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.b != 77) changes++;
    end
    $display("violated: successes=%0d changes=%0d", successes, changes);
    c.a[1] = 1;
    successes = 0;
    repeat (20) if (c.randomize() == 1) successes++;
    $display("satisfied: successes=%0d a=%0d %0d %0d",
             successes, c.a[0], c.a[1], c.a[2]);
  end
endmodule
