// 23.3.3.5: an interface array and the port array it connects to have the same size.
interface bus;
  logic v;
endinterface

module m(bus p[3]);
endmodule

module top;
  bus arr[4]();
  m u(.p(arr));
endmodule
