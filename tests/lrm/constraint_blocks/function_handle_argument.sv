// A handle as an argument is not a random variable. A function that reads inner.v through it gets
// the value from before solving (18.5.11, ruling 4 of completion-details).
module t;
  class Inner;
    rand bit [3:0] v;
    constraint c { v == 6; }
  endclass

  class Outer;
    rand Inner inner;
    rand bit [3:0] x;
    function bit [3:0] get(Inner i);
      return i.v;
    endfunction
    constraint c { x == get(inner); }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.inner = new;
    repeat (2) begin
      ret = o.randomize();
      $display("returned %0d: x=%0d v=%0d", ret, o.x, o.inner.v);
    end
  end
endmodule
