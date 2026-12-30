// Without a guard, the last iteration refers to a[3], which is an evaluation
// error. If that read returned 0, or its iteration were dropped, the calls would
// succeed.
module top;
  class C;
    rand bit [1:0] a[3];
    constraint c { foreach (a[i]) a[i + 1] >= a[i]; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.a = '{1, 2, 3};
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      foreach (c.a[i]) if (c.a[i] != i + 1) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
