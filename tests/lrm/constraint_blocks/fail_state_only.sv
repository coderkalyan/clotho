// A constraint over state variables only has to hold too: if it is false, the call fails
// (18.5, 18.6.1).
module t;
  class C;
    rand bit [7:0] x;
    int lim;
    constraint c { lim > 3; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 77;
    c.lim = 2;
    ret = c.randomize();
    $display("false: returned %0d x=%0d", ret, c.x);
    c.lim = 4;
    ret = c.randomize();
    $display("true: returned %0d", ret);
  end
endmodule
