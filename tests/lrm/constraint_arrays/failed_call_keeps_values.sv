// Five 2-bit elements cannot all be different, so the calls with on = 1 fail.
// They change no element, not even of the array that has no constraint.
module top;
  class C;
    bit on;
    rand bit [1:0] a[5];
    rand bit [7:0] b[2];
    constraint c {
      foreach (a[i]) foreach (a[j]) (on && i < j) -> a[i] != a[j];
    }
  endclass

  C c;
  bit [1:0] old_a[5];
  bit [7:0] old_b[2];
  int ok, successes, changes;

  initial begin
    c = new;
    ok = c.randomize();
    $display("off: ok=%0d", ok);
    old_a = c.a;
    old_b = c.b;
    c.on = 1;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      foreach (old_a[i]) if (c.a[i] != old_a[i]) changes++;
      foreach (old_b[i]) if (c.b[i] != old_b[i]) changes++;
    end
    $display("on: successes=%0d changes=%0d", successes, changes);
  end
endmodule
