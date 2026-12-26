// If the constraints of one contained object cannot be met, no object changes and no
// post_randomize() runs (18.5.8, 18.6.3).
module t;
  class Inner;
    rand bit [3:0] v;
    constraint c { v < 5; }
    function void post_randomize();
      $display("post_randomize of a contained object");
    endfunction
  endclass

  class Outer;
    rand Inner a, b;
    rand bit [3:0] x;
    constraint c { b.v > 8; }
    function void post_randomize();
      $display("post_randomize of the container");
    endfunction
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.a = new;
    o.b = new;
    o.x = 11;
    o.a.v = 12;
    o.b.v = 13;
    ret = o.randomize();
    $display("returned %0d: x=%0d a.v=%0d b.v=%0d", ret, o.x, o.a.v, o.b.v);
  end
endmodule
