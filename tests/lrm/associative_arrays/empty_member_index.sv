// 7.8.5: an empty value or null in an index does not make it invalid.
module top;
  class C;
    int v;
  endclass
  typedef struct {
    string s;
    C c;
  } key_t;
  int a[key_t];
  key_t k;
  initial begin
    k.s = "";
    k.c = null;
    a[k] = 6;
    $display("exists %0d value %0d", a.exists(k), a[k]);
    k.s = "x";
    $display("other exists %0d", a.exists(k));
  end
endmodule
