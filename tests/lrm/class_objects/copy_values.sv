// 8.12: a shallow copy has its own copy of every variable, arrays of any kind
// included. Changing the copy leaves the original alone.
class C;
  int i;
  string s;
  int f[3];
  struct { int a; int b[2]; } st;
  int d[];
  int q[$];
  int aa[string];
endclass

module top;
  C a, b;

  function void show(string name, C c);
    $display("%s: %0d %s f %0d st %0d %0d d %0d/%0d q %0d/%0d aa %0d/%0d", name,
             c.i, c.s, c.f[2], c.st.a, c.st.b[1], c.d.size(), c.d[0],
             c.q.size(), c.q[0], c.aa.num(), c.aa["k"]);
  endfunction

  initial begin
    a = new;
    a.i = 1;
    a.s = "one";
    a.f[2] = 7;
    a.st.a = 2;
    a.st.b[1] = 3;
    a.d = new[2];
    a.d[0] = 4;
    a.q.push_back(5);
    a.aa["k"] = 6;
    b = new a;
    show("copy", b);
    b.i = 11;
    b.s = "two";
    b.f[2] = 17;
    b.st.a = 12;
    b.st.b[1] = 13;
    b.d[0] = 14;
    b.q[0] = 15;
    b.q.push_back(0);
    b.aa["k"] = 16;
    b.aa["m"] = 0;
    show("changed", b);
    show("original", a);
  end
endmodule
