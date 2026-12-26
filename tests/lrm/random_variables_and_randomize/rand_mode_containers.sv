// 18.4, 18.8: the elements of a rand dynamic array or queue have modes, which stay
// with the element as it moves; a new element has the mode of the array, and a
// missing one sets nothing and reads as the array does.
class Leaf;
  rand int v;
endclass

typedef struct {
  rand int x [];
  rand int y;
} holder_t;

class C;
  rand int d [];
  rand int q [$];
  rand Leaf h [$];
  rand holder_t s;
endclass

module top;
  C p = new, other;
  int ok;
  Leaf a = new, b = new;

  task show(string tag);
    $write("%s q:", tag);
    foreach (p.q[i]) $write(" %0d", p.q[i].rand_mode());
    $write("\n");
  endtask

  initial begin
    p.q = '{1, 2, 3};
    p.q[1].rand_mode(0);
    show("set");
    p.q.push_front(0);
    show("front");
    p.q.push_back(4);
    p.q.insert(1, 9);
    show("insert");
    void'(p.q.pop_front());
    p.q.delete(0);
    show("pop");
    p.q.delete(1);
    p.q.push_back(5);
    show("delete");
    p.q = '{7, 8, 9};
    show("assign");

    p.q.rand_mode(0);
    p.q.push_back(10);
    show("off");
    p.q[1].rand_mode(1);
    show("one on");
    ok = p.randomize();
    $display("ok=%0d %0d %0d %0d %0d", ok, p.q[0], p.q[1] != 8, p.q[2], p.q[3]);
    p.q.rand_mode(1);
    show("on");

    p.q[2].rand_mode(0);
    p.q[9].rand_mode(0);
    p.q[-1].rand_mode(0);
    $display("missing %0d %0d size=%0d", p.q[9].rand_mode(), p.q[-1].rand_mode(), p.q.size());
    p.d = new [3];
    p.d[1] = 42;
    p.d[1].rand_mode(0);
    p.d = new [5] (p.d);
    $display("new copy %0d %0d", p.d[1].rand_mode(), p.d[4].rand_mode());
    ok = p.randomize();
    $display("ok=%0d d[1]=%0d q[2]=%0d others=%0d", ok, p.d[1], p.q[2], p.d[0] != 0 && p.d[4] != 0);
    other = new p;
    $display("copy %0d %0d", other.d[1].rand_mode(), p.d[1].rand_mode());
    p.d = new [5];
    $display("new %0d", p.d[1].rand_mode());

    p.h = '{a, b};
    p.h[0].rand_mode(0);
    a.v = 3;
    ok = p.randomize();
    $display("handles ok=%0d %0d %0d", ok, a.v, b.v != 0);

    p.s.x = new [3];
    p.s.x[2].rand_mode(0);
    ok = p.randomize();
    $display("member ok=%0d %0d %0d", ok, p.s.x[2], p.s.x[0] != 0);
    p.s.rand_mode(0);
    p.s.x[2].rand_mode(1);
    p.s.y = 6;
    ok = p.randomize();
    $display("member off ok=%0d x2=%0d y=%0d %0d", ok, p.s.x[2] != 0, p.s.y, p.s.x[0].rand_mode());

    p.rand_mode(0);
    $display("object off %0d %0d %0d", p.q[0].rand_mode(), p.d[0].rand_mode(), p.s.x[2].rand_mode());
    p.rand_mode(1);
    $display("object on %0d %0d %0d", p.q[2].rand_mode(), p.d[1].rand_mode(), p.h[0].rand_mode());
    ok = p.randomize(q);
    $display("named ok=%0d", ok);
  end
endmodule
