// Where the type of the handle is a type parameter, the names of the block are looked up
// in the class of each specialization (8.25, 18.7).
module t;
  class A;
    rand bit [15:0] x;
    int lim = 100;
  endclass
  class B;
    rand bit [15:0] x;
  endclass
  class Runner #(type T = A);
    int lim = 200;
    function int run(T t);
      return t.randomize() with { x == lim; };
    endfunction
  endclass

  A a = new;
  B b = new;
  Runner #(A) ra = new;
  Runner #(B) rb = new;
  int ret;

  initial begin
    ret = ra.run(a);
    $display("%0d %0d", ret, a.x);
    ret = rb.run(b);
    $display("%0d %0d", ret, b.x);
  end
endmodule
