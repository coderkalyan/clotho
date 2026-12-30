// One x bit makes the index unknown, which is an error in a constraint, although
// both values the x could stand for are valid indices. If the bad read returned
// 0 or one of those elements, the calls would succeed.
module top;
  class C;
    rand bit [1:0] a[4];
    logic [1:0] k = 2'b1x;
    constraint c { a[k] != 2; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.a = '{1, 1, 1, 1};
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      foreach (c.a[i]) if (c.a[i] != 1) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
