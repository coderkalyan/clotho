// An unguarded read past the end is an evaluation error: randomize() fails and
// x keeps its value. Iteration 0 reads q[2], which does not exist, and
// iteration 1 reads q[1]. If the bad read returned 0, or its iteration were
// dropped, the calls would succeed.
module top;
  class C;
    rand bit [2:0] x;
    bit [2:0] q[$] = {5, 6};
    constraint c { foreach (q[i]) x != q[q.size() - i]; }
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
