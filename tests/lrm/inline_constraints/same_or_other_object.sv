// local::y is a property of the object whose method runs, and the receiver of the call is
// not written as `this`: the name is a state variable (18.3, 18.7.1).
module t;
  class C;
    rand bit [15:0] x, y;
    constraint range { y inside {[100:200]}; }

    function int follow(C other);
      return other.randomize() with { x == local::y + 1; };
    endfunction
  endclass

  C a, b;
  int ret;

  initial begin
    a = new;
    b = new;
    a.y = 50;
    ret = a.follow(b);
    $display("other object: %0d, x %0d, caller's y %0d", ret, b.x, a.y);
  end
endmodule
