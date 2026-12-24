// 23.3.3.4: an array of interfaces is not an instance that a scalar port accepts.
interface bus;
  logic v;
endinterface

module m(bus p);
endmodule

module top;
  bus arr[2]();
  m u(.p(arr));
endmodule
