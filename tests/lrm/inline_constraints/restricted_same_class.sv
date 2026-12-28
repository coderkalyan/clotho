// In a method that randomizes another object of its own class, a name that is not in the
// identifier list is the property of the object whose method runs (18.7).
module t;
  class C;
    rand bit [15:0] x;
    int lim;

    function int run(C other);
      return other.randomize() with (x) { x == lim; };
    endfunction
  endclass

  C a, b;
  int ret;

  initial begin
    a = new;
    b = new;
    a.lim = 200;
    b.lim = 100;
    ret = a.run(b);
    $display("returned %0d: %0d", ret, b.x);
  end
endmodule
