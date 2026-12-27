// A false state guard removes a loop over a fixed-size array behind a null
// handle, with its error.
module top;
  class Cfg;
    int f[3];
  endclass

  class C;
    rand bit [2:0] x;
    Cfg cfg;
    constraint c { (cfg != null) -> foreach (cfg.f[i]) x != i; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
