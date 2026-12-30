// 18.6.2, 18.5.8: the pre_randomize and post_randomize hooks of each object reached through a rand
// array or queue run once in a call, an object reached twice counts once, and objects that a parent's
// pre_randomize creates in its array are randomized in that call.
module top;
  class L;
    rand int v;
    int pre, post;
    function void pre_randomize(); pre++; endfunction
    function void post_randomize(); post++; endfunction
  endclass

  class P;
    rand L h[];
    rand L q[$];
    function void pre_randomize();
      if (h.size() == 0) begin
        h = new[2];
        h[0] = new;
        h[1] = new;
      end
    endfunction
  endclass

  P p = new;
  L a = new, b = new;
  int ok;

  initial begin
    p.h = '{a, null, a};
    p.q = {b};
    ok = p.randomize();
    $display("ok=%0d a pre=%0d post=%0d b pre=%0d post=%0d", ok, a.pre, a.post, b.pre, b.post);
    p.h = new[0];
    p.q = {};
    ok = p.randomize();
    $display("created ok=%0d n=%0d h0 pre=%0d post=%0d h1 pre=%0d post=%0d", ok, p.h.size(),
             p.h[0].pre, p.h[0].post, p.h[1].pre, p.h[1].post);
  end
endmodule
