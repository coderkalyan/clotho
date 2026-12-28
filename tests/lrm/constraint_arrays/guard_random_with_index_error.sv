// RANDOM && ERROR is ERROR, so the calls fail, although the guard would be false
// without a[2] if a[0] were not 1. The variables keep their values.
module top;
  class C;
    rand bit [1:0] a[2], x;
    int k = 2;
    constraint c { (a[0] == 1 && a[k] == 2) -> x == 3; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.a = '{2, 3};
    c.x = 1;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.a[0] != 2 || c.a[1] != 3 || c.x != 1) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
