// A false state guard removes a loop over a fixed-size array behind a null
// handle, with its error. With an object, the loop applies for i = 0 to 2.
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

  task run(string name);
    bit [7:0] seen;
    int fails;
    seen = 0;
    fails = 0;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("%s fails=%0d seen=%b", name, fails, seen);
  endtask

  initial begin
    c = new;
    run("null");
    c.cfg = new;
    run("object");
  end
endmodule
