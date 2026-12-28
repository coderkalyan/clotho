// While the array is inactive, an x in an element is the value of a state
// variable, which is an error in a constraint. x keeps its value.
module top;
  class C;
    rand logic [1:0] a[2];
    rand bit [1:0] x;
    constraint c { foreach (a[i]) x != a[i]; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.a.rand_mode(0);
    c.a[0] = 1;
    c.a[1] = 2'bxx;
    c.x = 3;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.x != 3 || c.a[0] !== 1 || c.a[1] !== 2'bxx) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
