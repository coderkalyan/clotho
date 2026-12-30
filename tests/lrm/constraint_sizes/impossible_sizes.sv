// Only sizes that the array cannot have satisfy the constraints: above the bound
// of the queue, or negative. The calls return 0 and the arrays do not change.
module top;
  class AboveBound;
    rand int q[$:7];
    constraint c { q.size() > 8; }
  endclass

  class Negative;
    rand int d[];
    rand int n;
    constraint c { d.size() == n; n < 0; }
  endclass

  AboveBound above;
  Negative negative;
  int successes, changes;

  initial begin
    above = new;
    above.q = {4, 5};
    repeat (20) begin
      if (above.randomize() != 0) successes++;
      if (above.q.size() != 2 || above.q[0] != 4 || above.q[1] != 5) changes++;
    end
    $display("above bound: successes=%0d changes=%0d", successes, changes);

    successes = 0;
    changes = 0;
    negative = new;
    negative.d = '{4, 5};
    negative.n = 6;
    repeat (20) begin
      if (negative.randomize() != 0) successes++;
      if (negative.d.size() != 2 || negative.d[0] != 4 || negative.d[1] != 5) changes++;
      if (negative.n != 6) changes++;
    end
    $display("negative: successes=%0d changes=%0d", successes, changes);
  end
endmodule
