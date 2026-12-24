// 7.8.5: a struct index can be any expression of the type, not only a variable.
module top;
  typedef struct {
    int a, b;
  } key_t;
  int a[key_t], b[key_t];
  key_t arr[2];
  key_t by_name[string];
  key_t k1, k2;
  function automatic key_t make(int x, int y);
    key_t r;
    r = '{x, y};
    return r;
  endfunction
  initial begin
    k1 = '{3, 30};
    a[key_t'{3, 30}] = 1;
    $display("pattern %0d", a[k1]);
    a[make(3, 30)] = 2;
    $display("function %0d", a[k1]);
    arr[1] = k1;
    a[arr[1]] = 3;
    $display("array element %0d", a[k1]);
    by_name["z"] = k1;
    a[by_name["z"]] = 4;
    $display("entry %0d", a[k1]);
    k2 = '{4, 40};
    b[k2] = 10;
    a[k1] += b[k2];
    $display("two keys %0d", a[k1]);
    $display("num %0d", a.num());
  end
endmodule
