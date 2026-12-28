// With g = 0 the predicate !g || a.size() > 3 is TRUE whatever the size is: an unconditional
// constraint is generated (LRM 18.5.12), which does not use the size. So is the constraint
// that is that disjunction itself, equivalent to g -> a.size() > 3, and one that state makes
// true by its consequent, a.size() > 3 -> !g. The queue keeps its two elements (18.4).
module top;
  class Guard;
    rand bit [7:0] a[$:9];
    rand bit [3:0] n;
    bit g;
    constraint k { (!g || a.size() > 3) -> n == 1; }
  endclass

  class Whole;
    rand bit [7:0] a[$:9];
    bit g;
    constraint k { !g || a.size() > 3; }
  endclass

  class Consequent;
    rand bit [7:0] a[$:9];
    bit g;
    constraint k { a.size() > 3 -> !g; }
  endclass

  Guard p;
  Whole w;
  Consequent q;
  int fails, resized, wrong;

  initial begin
    p = new;
    w = new;
    q = new;
    repeat (50) begin
      p.a = '{1, 2};
      w.a = '{1, 2};
      q.a = '{1, 2};
      if (p.randomize() != 1 || w.randomize() != 1 || q.randomize() != 1) fails++;
      if (p.a.size() != 2 || w.a.size() != 2 || q.a.size() != 2) resized++;
      if (p.n != 1) wrong++;
    end
    $display("fails=%0d resized=%0d wrong=%0d", fails, resized, wrong);
    w.g = 1;
    repeat (50) begin
      if (w.randomize() != 1) fails++;
      if (w.a.size() <= 3) wrong++;
      q.g = 1;
      if (q.randomize() != 1) fails++;
      if (q.a.size() > 3) wrong++;
    end
    $display("fails=%0d wrong=%0d", fails, wrong);
  end
endmodule
