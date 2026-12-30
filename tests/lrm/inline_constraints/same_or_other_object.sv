// local::y is a property of the object whose method runs, and the receiver of the call is
// not written as `this`: the name is a state variable, also in a call that is made on that
// same object and gives y a new value (18.3, 18.7.1).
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
    ret = a.follow(a);
    $display("same object: %0d, y in range %0d, x %0d", ret,
             a.y >= 100 && a.y <= 200, a.x);
  end
endmodule
