// 18.4: the elements of rand dynamic arrays and queues are random, and the size
// stays as it is when nothing constrains it. An array of N elements takes the
// values that a fixed array of N takes from the same seed, and every object of an
// array of handles is randomized.
typedef enum { P = 3, Q = 9 } e_t;

class Leaf;
  rand int v;
endclass

class Fixed;
  rand int a[60];
  rand bit [7:0] b[3];
  rand Leaf l[3];
  function new();
    foreach (l[i]) l[i] = new;
  endfunction
endclass

class Sized;
  rand int a[];
  rand bit [7:0] b[$];
  rand Leaf l[$];
  function new();
    a = new[60];
    repeat (3) b.push_back(0);
    repeat (3) begin
      Leaf x = new;
      l.push_back(x);
    end
  endfunction
endclass

class Others;
  rand e_t e[];
  int plain[];
  Leaf h[$];
endclass

class Shrinks;
  rand Leaf l[$];
  function void pre_randomize();
    if (l.size() > 1) l.delete(1);
  endfunction
endclass

module top;
  Fixed f = new;
  Sized s = new;
  Others o = new;
  Shrinks h = new;
  Leaf x = new, y = new, z = new;
  int ok, bad;
  int q[$] = '{0, 0, 0};
  int seen[e_t];

  initial begin
    f.srandom(5);
    s.srandom(5);
    ok = f.randomize();
    ok += s.randomize();
    foreach (f.a[i]) bad += f.a[i] != s.a[i];
    foreach (f.b[i]) bad += f.b[i] != s.b[i];
    foreach (f.l[i]) bad += f.l[i].v != s.l[i].v;
    $display("ok=%0d differ=%0d size=%0d %0d %0d", ok, bad, s.a.size(), s.b.size(), s.l.size());

    o.e = new[50];
    ok = o.randomize();
    foreach (o.e[i]) seen[o.e[i]]++;
    $display("ok=%0d names=%0d size=%0d", ok, seen.num(), o.e.size());

    o.plain = new[4];
    ok = o.randomize(plain);
    $display("named ok=%0d %0d", ok, o.plain[0] != 0 || o.plain[3] != 0);
    o.h.push_back(x);
    ok = o.randomize(h);
    $display("handles ok=%0d %0d", ok, x.v != 0);
    x.v = 0;
    ok = o.randomize();
    $display("not named ok=%0d %0d", ok, x.v);

    ok = std::randomize(q);
    $display("scope ok=%0d %0d size=%0d", ok, q[0] != 0, q.size());

    h.l = '{x, y, z};
    ok = h.randomize();
    $display("removed ok=%0d size=%0d %0d %0d %0d", ok, h.l.size(), x.v != 0, y.v != 0, z.v != 0);

    o.e = new[0];
    ok = o.randomize();
    $display("empty ok=%0d size=%0d", ok, o.e.size());
    o.e = new[2];
    o.e = '{P, Q};
    o.rand_mode(0);
    ok = o.randomize();
    $display("off ok=%0d %0d %0d", ok, o.e[0] == P, o.e[1] == Q);
  end
endmodule
