// A name that the identifier list leaves out is looked up from the calling method, and where
// that finds a property of the object randomized, it is the object's random variable: here
// the size of its queue (18.4, 18.7, 18.7.1).
module t;
  class C;
    rand int q[$];
    rand int x;
    function int run();
      return randomize() with (x) { q.size() inside {[1:3]}; x == q.size(); };
    endfunction
  endclass
  C c;
  int ret;
  initial begin
    c = new;
    ret = c.run();
    $display("%0d %0d %0d", ret, c.q.size() inside {[1:3]}, c.x == c.q.size());
  end
endmodule
