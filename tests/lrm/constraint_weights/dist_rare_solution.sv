// Nonzero weights cannot make a call fail: the only solution is found although both of its values
// have a very small weight (18.5.3, 18.3).
module t;
  class C;
    rand bit [3:0] a, b;
    constraint c {
      a dist {[0:14] := 1000000, 15 := 1};
      b dist {[0:14] := 1000000, 15 := 1};
      a + b == 30;
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d a=%0d b=%0d", ret, c.a, c.b);
  end
endmodule
