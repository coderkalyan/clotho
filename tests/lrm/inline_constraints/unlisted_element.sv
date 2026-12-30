// An element of a queue of the object that the identifier list leaves out is the random
// element of the call (18.4, 18.7).
module t;
  class C;
    rand int q[$];
    rand int x;
    function new;
      q = '{1, 2};
    endfunction
    function int run();
      return randomize() with (x) { x == q[0]; };
    endfunction
  endclass
  C c;
  int ret;
  initial begin
    c = new;
    ret = c.run();
    $display("%0d %0d %0d", ret, c.q.size(), c.x == c.q[0]);
  end
endmodule
