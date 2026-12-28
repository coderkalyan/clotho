// 18.4: an empty array or queue is not resized and has nothing to randomize;
// the call succeeds and still randomizes the other variables.
module top;
  class Leaf;
    rand int v;
  endclass

  class C;
    rand int never[];
    rand int zero[];
    rand int q[$];
    rand Leaf h[];
    rand int x;
  endclass

  C p = new;
  int ok;

  initial begin
    p.zero = new[0];
    p.q.push_back(1);
    p.q.delete();
    ok = p.randomize();
    $display("ok=%0d never=%0d zero=%0d q=%0d h=%0d", ok, p.never.size(),
             p.zero.size(), p.q.size(), p.h.size());
    $display("x drawn=%0d", p.x != 0);
  end
endmodule
