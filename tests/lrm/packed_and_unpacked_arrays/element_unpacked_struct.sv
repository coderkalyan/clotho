module top;
  typedef struct {
    int n;
    string s;
    int v [2];
  } rec_t;
  rec_t a [2];
  initial begin
    a[1].n = 5;
    a[1].s = "five";
    a[1].v[1] = 55;
    a[0] = a[1];
    a[1].n = 6;
    a[1].v[1] = 66;
    $display("%0d %s %0d %0d", a[0].n, a[0].s, a[0].v[0], a[0].v[1]);
    $display("%0d %s %0d %0d", a[1].n, a[1].s, a[1].v[0], a[1].v[1]);
  end
endmodule
