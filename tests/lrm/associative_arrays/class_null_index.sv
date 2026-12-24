// 7.8.3: null is a valid class index; delete(null) removes that entry only.
module top;
  class C;
    int v;
  endclass
  int a[C];
  C c, n;
  initial begin
    c = new;
    a[c] = 1;
    a[null] = 5;
    $display("num %0d value %0d", a.num(), a[n]);
    a.delete(null);
    $display("num %0d exists %0d", a.num(), a.exists(null));
  end
endmodule
