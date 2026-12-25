// 7.5.1: contents are preserved when the source is the target under another name, or a
// part of it.
module test;
  class bag;
    int v[];
  endclass
  int m[][];
  int d[];
  bag g;
  bag h;
  int i;
  int j;
  initial begin
    m = new[2];
    m[1] = new[2];
    m[1][0] = 1;
    m[1][1] = 2;
    i = 1;
    j = 1;
    m[i] = new[3](m[j]);
    $display("index %0d: %0d %0d %0d", m[1].size(), m[1][0], m[1][1], m[1][2]);
    g = new;
    h = g;
    g.v = new[2];
    g.v[0] = 3;
    g.v[1] = 4;
    g.v = new[3](h.v);
    $display("handle %0d: %0d %0d %0d", g.v.size(), g.v[0], g.v[1], g.v[2]);
    d = new[4];
    d[0] = 1;
    d[1] = 2;
    d[2] = 3;
    d[3] = 4;
    d = new[3](d[1:2]);
    $display("slice %0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
  end
endmodule
