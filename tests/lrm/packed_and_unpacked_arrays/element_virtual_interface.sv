interface ifc;
  int d;
endinterface

module top;
  ifc i0();
  ifc i1();
  virtual ifc v [2];
  initial begin
    $display("%b", v[0] == null);
    v[0] = i0;
    v[1] = i1;
    v[1].d = 5;
    v[0].d = 4;
    $display("%0d %0d", i0.d, i1.d);
  end
endmodule
