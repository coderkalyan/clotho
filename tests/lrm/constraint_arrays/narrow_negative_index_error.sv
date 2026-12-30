// The 3-bit signed index -1 is below the range 0 to 7. Without its sign it would
// be the valid index 7. If the bad read returned 0, the calls would succeed too.
module top;
  class C;
    rand bit [1:0] a[8];
    bit signed [2:0] k = -1;
    constraint c { a[k] != 2; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    foreach (c.a[i]) c.a[i] = 1;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      foreach (c.a[i]) if (c.a[i] != 1) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
