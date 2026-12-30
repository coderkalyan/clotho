// The array is reached through element 1 of a queue of handles: 2 and 6 are
// excluded, and the values 0 and 1 of element 0 are not.
module top;
  class Cfg;
    int q[$];
  endclass

  class C;
    rand bit [2:0] x;
    Cfg list[$];
    constraint c { foreach (list[1].q[i]) x != list[1].q[i]; }
  endclass

  C c;
  Cfg cfg;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    cfg = new;
    cfg.q = {0, 1};
    c.list.push_back(cfg);
    cfg = new;
    cfg.q = {2, 6};
    c.list.push_back(cfg);
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
