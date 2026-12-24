// 23.3.3.5, 7.6: a port array is matched to the interface array from left to right.
interface bus;
  logic [7:0] v;
endinterface

module m(bus p[3:0]);
  logic [7:0] p3, p0;
  assign p3 = p[3].v;
  assign p0 = p[0].v;
endmodule

module top;
  bus arr[0:3]();
  m u(.p(arr));
  for (genvar g = 0; g < 4; g++) begin : l
    initial arr[g].v = g;
  end
  initial #1 $display("p[3]=%0d p[0]=%0d", u.p3, u.p0);
endmodule
