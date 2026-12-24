// 8.5: a property may have any type, and each object has its own copy of it.
class C;
  struct { int a; int b[2]; } s;
  int d[];
  int q[$];
  int aa[string];
  bit [7:0] v;
  int m[2][2];
  C next;
endclass

module top;
  C p, other;

  function void show(string name, C c);
    $display("%s: s.b[1] %0d, d %0d, q %0d, aa %0d, v %h, m[1][0] %0d", name,
             c.s.b[1], c.d.size(), c.q.size(), c.aa.num(), c.v, c.m[1][0]);
  endfunction

  initial begin
    p = new;
    other = new;
    p.s.b[1] = 5;
    p.d = new[2];
    p.d[1] = 7;
    p.q.push_back(3);
    p.aa["k"] = 4;
    p.v[5:4] = 2'b11;
    p.m[1][0] = 9;
    show("written", p);
    show("other", other);
    $display("elements %0d %0d %0d", p.d[1], p.q[0], p.aa["k"]);
    p.next = other;
    p.next.v[0] = 1'b1;
    p.next.s.b[1] = 8;
    show("other", other);
  end
endmodule
