// A rand variable reached by the receiver and a rand handle of the object is a random
// variable of the call (18.5.8, 18.7.1).
module t;
  class Inner;
    rand bit [7:0] v;
  endclass
  class C;
    rand Inner child = new;
  endclass
  C c;
  int ret;
  initial begin
    c = new;
    ret = c.randomize() with { c.child.v == 6; };
    $display("%0d %0d", ret, c.child.v);
  end
endmodule
