// 7.8.5: unpacked struct indices are the same when every member is equal.
module top;
  typedef struct {
    string name;
    int id;
  } key_t;
  int a[key_t];
  key_t k;
  initial begin
    k = '{"a", 1};
    a[k] = 10;
    k = '{"a", 2};
    a[k] = 20;
    k = '{"b", 1};
    a[k] = 30;
    $display("num %0d", a.num());
    k = '{"a", 1};
    $display("value %0d", a[k]);
    a[k] = 11;
    $display("num %0d", a.num());
  end
endmodule
