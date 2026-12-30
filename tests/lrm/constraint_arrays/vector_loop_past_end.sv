// A vector is a packed array. Without a guard, the iteration for bit 3 refers to
// v[4], which is an evaluation error. If that read returned 0, or its iteration
// were dropped, the calls would succeed.
module top;
  class C;
    rand bit [3:0] v;
    constraint c { foreach (v[b]) v[b + 1] >= v[b]; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.v = 10;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.v != 10) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
