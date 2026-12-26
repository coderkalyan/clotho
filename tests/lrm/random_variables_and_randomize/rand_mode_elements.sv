// 18.8: each element of a rand array has a mode, set and read at any index; a
// static array has one set of modes for all objects, and an index that reaches no
// element sets nothing. An inactive element keeps its value and is state to the
// constraints.
class C;
  rand int m[3][4];
  rand bit [7:0] big [200];
  static rand int s[70];
  rand int x;
  constraint c { x != m[1][2]; }
endclass

module top;
  C p = new, q = new;
  int i = 100, ok;
  logic [7:0] unknown;
  int m_old[3][4], s_old[70];
  int changed_m, changed_s;
  bit [199:0] changed_big;
  bit [7:0] big_old [200];

  initial begin
    p.m[1][2].rand_mode(0);
    p.m[2].rand_mode(0);
    p.m[0][1].rand_mode(0);
    p.m[0][1].rand_mode(1);
    $display("m %0d %0d %0d %0d %0d", p.m[1][2].rand_mode(), p.m[1][3].rand_mode(),
             p.m[2][0].rand_mode(), p.m[2][3].rand_mode(), p.m[0][1].rand_mode());

    p.big[i].rand_mode(0);
    p.big[199].rand_mode(0);
    p.big[200].rand_mode(0);
    p.big[-1].rand_mode(0);
    p.big[unknown].rand_mode(0);
    $display("big %0d %0d %0d %0d %0d %0d", p.big[0].rand_mode(), p.big[i].rand_mode(),
             p.big[199].rand_mode(), p.big[198].rand_mode(), p.big[200].rand_mode(),
             q.big[i].rand_mode());

    p.s[65].rand_mode(0);
    $display("s %0d %0d %0d", q.s[65].rand_mode(), C::s[64].rand_mode(), q.s[0].rand_mode());

    p.big[i] = 42;
    repeat (20) begin
      m_old = p.m;
      big_old = p.big;
      s_old = C::s;
      ok += p.randomize();
      foreach (m_old[a, b]) if (p.m[a][b] != m_old[a][b]) changed_m |= 1 << (a * 4 + b);
      foreach (big_old[a]) if (p.big[a] != big_old[a]) changed_big[a] = 1;
      foreach (s_old[a]) if (C::s[a] != s_old[a]) changed_s += a == 65;
    end
    $display("ok=%0d m=%h static65=%0d", ok, changed_m, changed_s);
    $display("big: %0d changed, 100 %0d, 199 %0d, value %0d", $countones(changed_big),
             changed_big[100], changed_big[199], p.big[i]);

    ok = p.randomize() with { big[i] == 42; big[3] == big[i] + 1; };
    $display("inline: ok=%0d %0d %0d", ok, p.big[100], p.big[3]);
    ok = p.randomize() with { big[i] == 43; };
    $display("inline on an inactive element: ok=%0d", ok);

    p.big.rand_mode(0);
    $display("off %0d %0d %0d", p.big[5].rand_mode(), p.big[200].rand_mode(), p.m[0][0].rand_mode());
    p.big[5].rand_mode(1);
    $display("one on %0d %0d %0d", p.big[5].rand_mode(), p.big[6].rand_mode(), p.big[200].rand_mode());
    p.rand_mode(1);
    $display("all on %0d %0d %0d", p.big[6].rand_mode(), p.m[2][0].rand_mode(), q.s[65].rand_mode());
    p.rand_mode(0);
    $display("all off %0d %0d %0d", p.big[6].rand_mode(), p.m[0][0].rand_mode(), q.s[1].rand_mode());
  end
endmodule
