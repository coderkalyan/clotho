// FALSE && RANDOM is FALSE, so with g = 0 (or cfg null) these constraints are eliminated
// whatever the size is (LRM 18.5.12, Figure 18-3): the size is not constrained and the
// queue keeps its two elements (18.4). With g = 1 the predicate depends on the size, which
// is then chosen.
module top;
  class Cfg; int max = 1; endclass

  class Imp;
    rand bit [7:0] a[$:9];
    rand bit [3:0] n;
    bit g;
    constraint k { (g && a.size() > 3) -> n == 1; }
  endclass

  class IfElse;
    rand bit [7:0] a[$:9];
    rand bit [3:0] n;
    Cfg cfg;
    constraint k { if (cfg != null && a.size() > cfg.max) n == 1; else n == 2; }
  endclass

  class Loop;
    rand bit [7:0] a[$:9];
    rand bit [3:0] b[];
    constraint k { foreach (b[i]) (i > 0 && a.size() > i) -> b[i] == 1; }
  endclass

  class Around;
    rand bit [7:0] a[$:9];
    rand bit [3:0] b[2];
    bit g;
    constraint k { if (g && a.size() > 3) foreach (b[i]) b[i] == 1; }
  endclass

  Imp p;
  IfElse e;
  Loop l;
  Around o;
  int fails, resized, wrong;
  bit low, high;

  initial begin
    p = new;
    e = new;
    l = new;
    o = new;
    l.b = new[1];
    repeat (50) begin
      p.a = '{1, 2};
      e.a = '{1, 2};
      l.a = '{1, 2};
      o.a = '{1, 2};
      if (p.randomize() != 1 || e.randomize() != 1 || l.randomize() != 1 || o.randomize() != 1) fails++;
      if (p.a.size() != 2 || e.a.size() != 2 || l.a.size() != 2 || o.a.size() != 2) resized++;
      if (e.n != 2) wrong++;
    end
    $display("fails=%0d resized=%0d wrong=%0d", fails, resized, wrong);
    p.g = 1;
    resized = 0;
    repeat (200) begin
      if (p.randomize() != 1) fails++;
      if (p.a.size() > 3) begin
        high = 1;
        if (p.n != 1) wrong++;
      end else low = 1;
    end
    $display("fails=%0d wrong=%0d low=%0d high=%0d", fails, wrong, low, high);
  end
endmodule
