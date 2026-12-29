// An evaluation error in the condition of -> or if is an error of the whole construct, whatever
// the body is (18.5.12, 11.4.7). Here the condition reads a null handle, so both calls fail.
module t;
  class H;
    int v = 1;
  endclass

  class Implies;
    rand bit [3:0] y;
    H h;
    constraint c { (h.v == 1) -> y == 3; }
  endclass

  class IfElse;
    rand bit [3:0] y;
    H h;
    constraint c { if (h.v == 1) y == 3; else y == 4; }
  endclass

  Implies a;
  IfElse b;
  int ok;

  initial begin
    a = new;
    b = new;
    ok = a.randomize();
    $display("implication returned %0d", ok);
    ok = b.randomize();
    $display("if returned %0d", ok);
  end
endmodule
