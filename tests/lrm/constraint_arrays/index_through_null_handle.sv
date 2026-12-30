// The index cannot be evaluated because h is null. That is an evaluation error.
// If the read returned 0 or element 0, the calls would succeed.
module top;
  class Cfg;
    int k;
  endclass

  class C;
    rand bit [1:0] a[2];
    Cfg h;
    constraint c { a[h.k] != 2; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.a = '{1, 1};
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      foreach (c.a[i]) if (c.a[i] != 1) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
