// A reduction over a slice of random elements can be the consequence or the condition of an
// implication with random variables, and both sides constrain each other (18.5.5). The slice is
// q[1:2], so with b == 1 the element q[0] can still be 0.
module t;
  class C;
    rand bit b, f;
    rand bit q[$] = {0, 0, 0, 0};
    int lo = 1, hi = 2;
    constraint consequence { b -> q[lo:hi].and() == 1; }
    constraint condition { q[lo:hi].or() == 0 -> f == 1; }
  endclass

  C c;
  bit failed, wrong_consequence, wrong_condition;
  bit both_ones, not_ones, f_0, outside_0;

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.b && !(c.q[1] && c.q[2])) wrong_consequence = 1;
      if (!c.q[1] && !c.q[2] && !c.f) wrong_condition = 1;
      if (c.b) both_ones = 1;
      if (!c.b && !(c.q[1] && c.q[2])) not_ones = 1;
      if (!c.f) f_0 = 1;
      if (c.b && !c.q[0]) outside_0 = 1;
    end
    $display("failed %0d", failed);
    $display("wrong consequence %0d, wrong condition %0d", wrong_consequence, wrong_condition);
    $display("b can be 1: %0d, elements can be free: %0d", both_ones, not_ones);
    $display("f can be 0: %0d, q[0] can be 0 with b 1: %0d", f_0, outside_0);
  end
endmodule
