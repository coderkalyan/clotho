// A circle of three orderings, closed by an inline one, is an error of that call: it returns 0
// and changes no variable. A call without the circle succeeds (18.5.9; request: ruling on
// circular orderings).
module t;
  class C;
    rand bit [7:0] a, b, d;
    constraint order { solve a before b; solve b before d; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.a = 11;
    c.b = 22;
    c.d = 33;
    ret = c.randomize() with { solve d before a; };
    $display("circle: returned %0d: %0d %0d %0d", ret, c.a, c.b, c.d);
    ret = c.randomize();
    $display("no circle: returned %0d", ret);
  end
endmodule
