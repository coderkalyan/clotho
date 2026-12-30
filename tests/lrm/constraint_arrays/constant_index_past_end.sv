// A constant index past the end is an evaluation error when randomize() is
// called. If the bad read returned 0, the calls would succeed.
module top;
  class C;
    rand bit [1:0] a[2];
    constraint c { a[2] != 1; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.a = '{1, 1};
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      foreach (c.a[i]) if (c.a[i] != 1) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
