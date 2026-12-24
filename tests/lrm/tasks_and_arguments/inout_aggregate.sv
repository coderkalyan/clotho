module top;
  typedef struct {
    int n;
    int a[2];
  } record_t;
  record_t v;
  int f[2];
  task adjust(inout record_t r, inout int x[2]);
    r.n = r.n + 1;
    x[1] = x[1] + 1;
  endtask
  initial begin
    v = '{7, '{5, 6}};
    f = '{1, 2};
    adjust(v, f);
    $display("%0d %0d %0d", v.n, v.a[0], v.a[1]);
    $display("%0d %0d", f[0], f[1]);
  end
endmodule
