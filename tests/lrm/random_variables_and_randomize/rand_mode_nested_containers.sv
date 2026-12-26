// 18.4, 18.8: the elements of containers inside containers, and the members of
// structures in containers, have modes of their own, which stay with the element
// as it moves.
module m;
  typedef struct { rand bit [7:0] a; rand bit [7:0] b; rand bit [7:0] x[2]; } s_t;
  class C;
    rand s_t q[$];
    rand bit [7:0] d[][];
    rand bit [7:0] f[][2];
  endclass
  function automatic string sh(C c);
    string r = "";
    foreach (c.q[i]) r = {r, $sformatf("[%0d %0d %0d,%0d]", c.q[i].a != 0, c.q[i].b != 0, c.q[i].x[0] != 0, c.q[i].x[1] != 0)};
    r = {r, " d="};
    foreach (c.d[i]) begin r = {r, "{"}; foreach (c.d[i][j]) r = {r, c.d[i][j] != 0 ? "1" : "0"}; r = {r, "}"}; end
    r = {r, " f="};
    foreach (c.f[i]) foreach (c.f[i][j]) r = {r, c.f[i][j] != 0 ? "1" : "0"};
    return r;
  endfunction
  function automatic void clear(C c);
    foreach (c.q[i]) begin c.q[i].a = 0; c.q[i].b = 0; c.q[i].x[0] = 0; c.q[i].x[1] = 0; end
    foreach (c.d[i,j]) c.d[i][j] = 0;
    foreach (c.f[i,j]) c.f[i][j] = 0;
  endfunction
  function automatic void go(C c, string name);
    // Several calls, so that a random element is all but surely nonzero in one.
    s_t q[$]; bit [7:0] d[][]; bit [7:0] f[][2];
    clear(c);
    q = c.q; d = c.d; f = c.f;
    repeat (8) begin
      void'(c.randomize());
      foreach (q[i]) begin q[i].a |= c.q[i].a; q[i].b |= c.q[i].b; q[i].x[0] |= c.q[i].x[0]; q[i].x[1] |= c.q[i].x[1]; end
      foreach (d[i,j]) d[i][j] |= c.d[i][j];
      foreach (f[i,j]) f[i][j] |= c.f[i][j];
    end
    foreach (q[i]) begin c.q[i].a = q[i].a; c.q[i].b = q[i].b; c.q[i].x[0] = q[i].x[0]; c.q[i].x[1] = q[i].x[1]; end
    foreach (d[i,j]) c.d[i][j] = d[i][j];
    foreach (f[i,j]) c.f[i][j] = f[i][j];
    $display("%s: %s", name, sh(c));
  endfunction
  initial begin
    static C c = new;
    static s_t e = '{0, 0, '{0, 0}};
    repeat (3) c.q.push_back(e);
    c.d = new[2]; c.d[0] = new[3]; c.d[1] = new[2];
    c.f = new[2];
    go(c, "all");
    c.q[1].a.rand_mode(0);
    c.q[2].x[1].rand_mode(0);
    c.d[1][0].rand_mode(0);
    c.f[0][1].rand_mode(0);
    go(c, "some");
    $display("%0d %0d %0d %0d %0d %0d", c.q[1].a.rand_mode(), c.q[1].b.rand_mode(), c.q[2].x[1].rand_mode(),
             c.d[1][0].rand_mode(), c.d[0][0].rand_mode(), c.f[0][1].rand_mode());
    c.q.delete(0);
    go(c, "delete");
    $display("%0d %0d %0d", c.q[0].a.rand_mode(), c.q[1].x[1].rand_mode(), c.q[1].x[0].rand_mode());
    c.q.push_front(e);
    c.q[1].rand_mode(0);
    go(c, "whole element");
    c.q.rand_mode(0); c.d.rand_mode(0);
    go(c, "off");
    c.d[1][1].rand_mode(1);
    c.q[1].x.rand_mode(1);
    go(c, "one on");
    c.rand_mode(1);
    go(c, "object on");
  end
endmodule
