// A loop over a queue of the object that the identifier list leaves out reads its elements,
// which the same call draws (18.4, 18.5.7.1, 18.7).
module t;
  class C;
    rand int q[$];
    rand int x;
    function new;
      q = '{1, 2};
    endfunction
    function int run();
      return randomize() with (x) { foreach (q[i]) x != q[i]; };
    endfunction
  endclass
  C c;
  int ret;
  initial begin
    c = new;
    ret = c.run();
    $display("%0d %0d %0d", ret, c.q.size(), c.x != c.q[0] && c.x != c.q[1]);
  end
endmodule
