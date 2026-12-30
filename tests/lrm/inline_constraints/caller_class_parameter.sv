// A call in a method of a parameterized class uses the parameter of the caller's own
// specialization (8.25, 18.7).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  class Caller #(int N = 1);
    function int run(C c);
      return c.randomize() with { x == 100 * N; };
    endfunction
  endclass

  C c;
  Caller #(3) three;
  Caller #(4) four;
  int ret;

  initial begin
    c = new;
    three = new;
    four = new;
    ret = three.run(c);
    $display("3: %0d, %0d", ret, c.x);
    ret = four.run(c);
    $display("4: %0d, %0d", ret, c.x);
  end
endmodule
