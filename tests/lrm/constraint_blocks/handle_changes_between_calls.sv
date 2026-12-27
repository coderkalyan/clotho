// Each call iterates over the array of the object that cfg refers to then.
module top;
  class Cfg;
    int q[$];
  endclass

  class C;
    rand bit [2:0] x;
    Cfg cfg;
    constraint c { foreach (cfg.q[i]) x != cfg.q[i]; }
  endclass

  C c;
  Cfg first, second;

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
    first = new;
    second = new;
    first.q = {0, 1, 2};
    second.q = {7};
    c.cfg = first;
    run("first");
    c.cfg = second;
    run("second");
  end
endmodule
