// 7.9.11, 6.21, 8.4: an array with a default belongs to one object, and an automatic
// one is initialized again at each call.
module top;
  class C;
    int m[int] = '{default: 7};
  endclass
  C c1, c2;
  int v;
  function automatic int once(int k);
    int t[int] = '{default: 8};
    t[k]++;
    return t.num() * 100 + t[k];
  endfunction
  initial begin
    c1 = new;
    c2 = new;
    c1.m[1]++;
    $display("object %0d num %0d", c1.m[1], c1.m.num());
    $display("other object %0d num %0d", c2.m[1], c2.m.num());
    v = once(1);
    $display("first call %0d", v);
    v = once(2);
    $display("second call %0d", v);
  end
endmodule
