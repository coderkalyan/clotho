// The array has four elements, but 1 is not one of its indices 3 to 6. If the
// bad read returned 0 or another element, the calls would succeed.
module top;
  class C;
    rand bit [1:0] a[3:6];
    int k = 1;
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
