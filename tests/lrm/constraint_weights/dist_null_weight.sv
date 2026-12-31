// A weight that is read through a null handle is an evaluation error: the call fails, and x keeps
// its value (18.5.3, 18.5.12, 18.6.3).
module t;
  class Weights;
    int w = 1;
  endclass

  class C;
    rand bit x;
    Weights p;
    constraint c { x dist {0 := p.w, 1 := 1}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 0;
    ret = c.randomize();
    $display("null: returned %0d x=%0d", ret, c.x);
    c.p = new;
    ret = c.randomize();
    $display("object: returned %0d", ret);
  end
endmodule
