module top;
  typedef struct {
    int n = 7;
    int m;
  } rec_t;
  rec_t a [2];
  initial begin
    $display("%0d %0d", a[0].n, a[0].m);
    $display("%0d %0d", a[1].n, a[1].m);
  end
endmodule
