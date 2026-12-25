module top;
  typedef struct {
    logic [3:0] l;
    int n;
    string s;
    real r;
  } rec_t;
  rec_t a [2][2];
  rec_t t;
  int i, j;

  function void show(string label, rec_t v);
    $display("%s %b %0d [%s] %.2f", label, v.l, v.n, v.s, v.r);
  endfunction

  function rec_t get(int k);
    return a[0][k];
  endfunction

  initial begin
    t.l = 4'h1;
    t.n = 2;
    t.s = "three";
    t.r = 4.0;
    for (i = 0; i < 2; i++)
      for (j = 0; j < 2; j++)
        a[i][j] = t;
    i = 2;
    j = -1;
    t = a[0][i];
    show("above", t);
    t = a[1][j];
    show("below", t);
    show("argument", a[0][i]);
    t = get(i);
    show("returned", t);
    $display("member %b %0d [%s] %.2f",
             a[0][i].l, a[0][i].n, a[0][i].s, a[0][i].r);
    t.l = 4'h0;
    $display("== ambiguous %b", a[0][i] == t);
    t.n = 1;
    $display("== different %b", a[0][i] == t);
  end
endmodule
