// 7.8.5, 7.8.6: a struct index with an x member is invalid: a read gives the
// nonexistent entry value, a write is ignored, and it names no entry.
module top;
  typedef struct {
    int n;
    logic [3:0] v;
  } key_t;
  int a[key_t];
  key_t k;
  initial begin
    k = '{1, 4'b0000};
    a[k] = 5;
    k.v = 4'b0x00;
    $display("read %0d", a[k]);
    a[k] = 6;
    $display("write num %0d", a.num());
    $display("exists %0d", a.exists(k));
    a.delete(k);
    $display("delete num %0d", a.num());
    k.v = 4'b0000;
    $display("value %0d", a[k]);
  end
endmodule
