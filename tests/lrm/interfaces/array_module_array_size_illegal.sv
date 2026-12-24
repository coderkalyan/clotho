// 23.3.3.5: an interface array and the module array it connects to have the same size.
interface bus;
  logic v;
endinterface

module m(bus p);
endmodule

module top;
  bus arr[4]();
  m u[3](.p(arr));
endmodule
