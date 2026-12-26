// In a method that randomizes another object of its own class, x is the variable of that
// object and local::x is that of the object whose method runs (18.7.1).
module t;
  class C;
    rand bit [15:0] x;

    function int follow(C other);
      return other.randomize() with { x == local::x + 1; };
    endfunction
  endclass

  C a, b;
  int ret;

  initial begin
    a = new;
    b = new;
    a.x = 100;
    ret = a.follow(b);
    $display("returned %0d: %0d, caller %0d", ret, b.x, a.x);
  end
endmodule
