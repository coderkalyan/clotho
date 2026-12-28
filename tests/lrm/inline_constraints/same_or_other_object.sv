// local::y is a property of the object whose method runs. It is a random variable if that is
// also the object the call randomizes, and a state variable if not. One call can meet both
// cases (18.5.8, 18.7.1).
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
    $display("same object: %0d, y in range %0d, x == y + 1 %0d", ret,
             a.y >= 100 && a.y <= 200, a.x == a.y + 1);
  end
endmodule
