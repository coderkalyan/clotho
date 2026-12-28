// An index past the end is an evaluation error for an inactive array too. If the
// read of a[2] returned 0, the calls would succeed.
module top;
  class C;
    rand bit [1:0] a[2];
    rand bit [1:0] x;
    constraint c { foreach (a[i]) x != a[i + 1]; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.a.rand_mode(0);
    c.a = '{1, 2};
    c.x = 3;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.x != 3) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
