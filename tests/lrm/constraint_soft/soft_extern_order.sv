// The priority of an external block comes from the place of its prototype, not from that of the
// block (18.5.13.1).
module t;
  class C;
    rand bit [3:0] x;
    extern constraint first;
    extern constraint second;
  endclass

  constraint C::second { soft x == 2; }
  constraint C::first { soft x == 1; }

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d x=%0d", ret, c.x);
  end
endmodule
