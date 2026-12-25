// Restoring the RNG state of an object restores its sequence of solutions, so the solver
// has no random state of its own (18.13.4, 18.13.5, 18.14.3).
module t;
  class C;
    rand bit [7:0] a, b;
    constraint c { a < b; }
  endclass

  C c;
  string state;
  bit [15:0] values[20];
  bit same;

  initial begin
    c = new;
    same = 1;
    repeat (3) if (c.randomize() != 1) same = 0;
    state = c.get_randstate();
    c.a = 0;
    c.b = 0;
    foreach (values[i]) begin
      if (c.randomize() != 1) same = 0;
      values[i] = {c.a, c.b};
    end
    c.set_randstate(state);
    c.a = 0;
    c.b = 0;
    foreach (values[i]) begin
      if (c.randomize() != 1) same = 0;
      if ({c.a, c.b} != values[i]) same = 0;
    end
    $display("same sequence: %0d", same);
  end
endmodule
