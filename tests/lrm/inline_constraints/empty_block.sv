// A constraint block can be empty. The call then has the constraints of the class only
// (18.5, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    constraint fixed { x == 900; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with {};
    $display("no list: %0d, %0d", ret, c.x);
    c.x = 0;
    ret = c.randomize() with (x) {};
    $display("list: %0d, %0d", ret, c.x);
  end
endmodule
