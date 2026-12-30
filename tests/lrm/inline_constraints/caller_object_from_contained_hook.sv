// The block reads the caller's object after all pre_randomize() hooks, also after that of an
// object that the randomized object contains (18.5.8, 18.6.2, 18.7).
module t;
  class Caller;
    int lim = 3;
  endclass

  class Inner;
    rand bit [7:0] v;
    Caller owner;

    function void pre_randomize();
      owner.lim = owner.lim + 5;
    endfunction
  endclass

  class C;
    rand bit [15:0] x;
    rand Inner inner;
  endclass

  class Runner extends Caller;
    function int run(C c);
      return c.randomize() with { x == lim; };
    endfunction
  endclass

  C c;
  Runner runner;
  int ret;

  initial begin
    c = new;
    runner = new;
    c.inner = new;
    c.inner.owner = runner;
    ret = runner.run(c);
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
