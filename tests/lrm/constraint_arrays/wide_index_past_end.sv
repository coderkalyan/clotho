// The index is 2**32 + 1. Its lower 32 bits alone would be the valid index 1. If
// the bad read returned 0 or that element, the calls would succeed.
module top;
  class C;
    rand bit [1:0] a[4];
    longint k = 64'h1_0000_0001;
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
