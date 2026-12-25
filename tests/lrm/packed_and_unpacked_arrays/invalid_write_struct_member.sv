module top;
  typedef struct {
    int n;
    string s;
  } rec_t;
  struct {
    int pre;
    rec_t a [2];
    int post;
  } b;
  rec_t bad;
  integer at [3] = '{2, -1, 'x};
  int k;

  function void show(string label);
    $display("%s %0d: %0d, %0d %s, %0d %s, %0d", label, at[k], b.pre,
             b.a[0].n, b.a[0].s, b.a[1].n, b.a[1].s, b.post);
  endfunction

  initial begin
    b.pre = 7;
    b.a[0].n = 1;
    b.a[0].s = "one";
    b.a[1].n = 2;
    b.a[1].s = "two";
    b.post = 8;
    bad.n = 99;
    bad.s = "bad";
    for (k = 0; k < 3; k++) begin
      b.a[at[k]].n = 99;
      b.a[at[k]].s = "bad";
      show("member");
      b.a[at[k]] = bad;
      show("whole");
    end
  end
endmodule
