// A fixed-size array behind a null handle is an evaluation error, although the
// body does not read it. The bounds are known from the type, so the LRM could
// also be read as giving three iterations; the expected failure records the
// ruling in LRM_NOTES 269.
module top;
  class Cfg;
    int f[3];
  endclass

  class C;
    rand bit [2:0] x;
    Cfg cfg;
    constraint c { foreach (cfg.f[i]) x != i; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    c.x = 5;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.x != 5) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
