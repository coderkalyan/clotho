// A random variable of the object stays random where a name of the caller's is the
// receiver of the call followed by it, or local:: in a method of the object. Another
// handle to the same object reads a state variable, so a constraint that is false of its
// value fails the call (18.6.1, 18.7.1).
module t;
  class C;
    rand bit [15:0] x;

    function int run();
      return randomize() with { local::x == 300; };
    endfunction
  endclass

  C c, same;
  int ret;

  initial begin
    c = new;
    same = c;
    ret = c.randomize() with { local::c.x == 100; };
    $display("local::c.x: %0d, %0d", ret, c.x);
    ret = c.randomize() with { same.x == 200; };
    $display("same.x: %0d, %0d", ret, c.x);
    ret = c.run();
    $display("local::x: %0d, %0d", ret, c.x);
  end
endmodule
