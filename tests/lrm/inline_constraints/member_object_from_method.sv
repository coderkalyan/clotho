// A method randomizes a member object of its own object. Only the member object takes part:
// the rand property of the caller's object is a state variable and the constraint of the
// caller's class is not applied (18.5.8, 18.7).
module t;
  class Inner;
    rand bit [15:0] v;
  endclass

  class Outer;
    rand Inner inner;
    rand bit [15:0] lim;
    constraint low { lim < 50; }

    function int run();
      return inner.randomize() with { v == lim + 1; };
    endfunction
  endclass

  Outer outer;
  int ret;

  initial begin
    outer = new;
    outer.inner = new;
    outer.lim = 99;
    ret = outer.run();
    $display("returned %0d: %0d, lim %0d", ret, outer.inner.v, outer.lim);
  end
endmodule
