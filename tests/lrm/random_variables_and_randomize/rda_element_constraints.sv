// 18.5.8 b: an object reached through a rand array or queue is randomized as a rand handle is, so
// its constraints hold. The object reached twice is randomized once.
module top;
  class Leaf;
    rand bit [7:0] v;
    int id;
    constraint k { v == id + 10; }
  endclass

  class P;
    rand Leaf h[];
    rand Leaf q[$];
  endclass

  P p = new;
  Leaf a = new, b = new;
  int ok;

  initial begin
    a.id = 1;
    b.id = 2;
    p.h = '{a, null, a};
    p.q = {b};
    ok = p.randomize();
    $display("ok=%0d a=%0d b=%0d", ok, a.v, b.v);
  end
endmodule
