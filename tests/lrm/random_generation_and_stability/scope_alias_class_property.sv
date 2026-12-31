// Arguments that are elements of properties of the class the call is in are random under every
// spelling of their indexes, with `this.` or without it (18.11, 18.12.1).
module class_property;
  typedef struct {
    int v[2];
  } s_t;

  class B;
    int a[2] = '{900, 901};
  endclass

  class C extends B;
    int b[2] = '{900, 901};
    int m[2][2] = '{'{900, 901}, '{902, 903}};
    s_t s;
    int q[$] = '{900, 901};
    int aa[int];

    function void run();
      int ok, k = 1;
      ok = std::randomize(a[0]) with { foreach (a[i]) if (i == 0) a[i] == 5; };
      $display("inherited %0d %0d %0d", ok, a[0], a[1]);
      ok = std::randomize(this.b[1]) with { foreach (b[i]) if (i == 1) b[i] == 6; };
      $display("this argument %0d %0d %0d", ok, b[0], b[1]);
      ok = std::randomize(b[0]) with { foreach (this.b[i]) if (i == 0) this.b[i] == 7; };
      $display("this name %0d %0d %0d", ok, b[0], b[1]);
      ok = std::randomize(m[1]) with { foreach (m[i, j]) if (i == k) m[i][j] == 10 + j; };
      $display("row %0d %0d %0d %0d %0d", ok, m[0][0], m[0][1], m[1][0], m[1][1]);
      s.v = '{900, 901};
      ok = std::randomize(s.v[1]) with { s.v[k] == 8; };
      $display("member %0d %0d %0d", ok, s.v[0], s.v[1]);
      ok = std::randomize(q[1]) with { q[k] == 9; };
      $display("queue %0d %0d %0d", ok, q[0], q[1]);
      aa[1] = 900;
      aa[2] = 901;
      ok = std::randomize(aa[1]) with { aa[k] == 11; };
      $display("associative %0d %0d %0d", ok, aa[1], aa[2]);
    endfunction
  endclass

  C c;
  initial begin
    c = new;
    c.run();
  end
endmodule
