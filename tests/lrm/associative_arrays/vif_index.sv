// 7.8.5, 25.9: a virtual interface, which has the equality operator, is a legal index
// type; the index is the interface instance.
interface probe_if;
  bit v;
endinterface

module top;
  probe_if i1();
  probe_if i2();
  typedef virtual probe_if vif_t;
  int a[vif_t];
  vif_t v;
  initial begin
    v = i1;
    a[v] = 1;
    v = i2;
    $display("second exists %0d", a.exists(v));
    a[v] = 2;
    v = i1;
    $display("num %0d first %0d", a.num(), a[v]);
  end
endmodule
