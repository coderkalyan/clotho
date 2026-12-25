// 7.8.7, 7.9.4: first() writes a struct index into a nonexistent element of another
// array, which is allocated.
module top;
  typedef struct {
    string s;
    int i;
  } key_t;
  int a[key_t];
  key_t kk[int];
  key_t k;
  int status;
  initial begin
    k = '{"m", 4};
    a[k] = 0;
    status = a.first(kk[1]);
    $display("first %0d num %0d", status, kk.num());
    $display("index %s %0d", kk[1].s, kk[1].i);
  end
endmodule
