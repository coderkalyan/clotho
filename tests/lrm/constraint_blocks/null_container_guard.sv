// A false guard removes a whole loop whose array is behind a null handle.
module top;
  class Cfg;
    int q[$];
  endclass

  class C;
    rand bit [2:0] x;
    Cfg cfg;
    constraint c { if (cfg != null) foreach (cfg.q[i]) x != cfg.q[i]; }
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
    c.cfg.q = {1, 6};
    run("object");
  end
endmodule
