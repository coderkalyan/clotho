// a[0] is a random element with the bits 2 to 0, so bit 3 is an index out of
// bounds, which is an evaluation error in a constraint. If the bad read returned
// 0 or a bit of a[1], the calls would succeed.
module top;
  class C;
    rand bit [2:0] a[2];
    int k = 3;
    constraint c { a[0][k] == 0; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.a = '{5, 6};
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.a[0] != 5 || c.a[1] != 6) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
