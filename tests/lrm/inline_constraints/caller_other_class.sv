// The block reads rand properties of the caller's object, whose class is unrelated to that of
// the object randomized and has more properties. They are state, and the call runs each hook
// once (18.6.2, 18.7.1).
module t;
  class Item;
    rand bit [7:0] addr;
    int pre, posts;
    function void pre_randomize();
      pre++;
    endfunction
    function void post_randomize();
      posts++;
    endfunction
  endclass
  class Seq;
    int pad;
    rand bit [7:0] low, high, addr;
    function int go(Item it);
      return it.randomize() with { addr == local::addr; };
    endfunction
  endclass
  Item it;
  Seq s;
  int ret;
  initial begin
    it = new;
    s = new;
    s.addr = 9;
    ret = s.go(it);
    $display("returned %0d: %0d, hooks %0d %0d, caller %0d", ret, it.addr, it.pre, it.posts, s.addr);
  end
endmodule
