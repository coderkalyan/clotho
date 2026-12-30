// A conjunction of guards with none false and one that is an error is an error, so the
// call fails and changes nothing (18.5.12, Figure 18-3).
module t;
  class D;
    int x;
  endclass

  class C;
    rand bit [1:0] x, y;
    D a, b;
    constraint c1 { (x < y && a.x > b.x && a.x == 5) -> x + y == 3; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.a = new;
    c.a.x = 5;
    c.x = 1;
    c.y = 1;
    ret = c.randomize();
    $display("returned %0d: %0d %0d", ret, c.x, c.y);
  end
endmodule
