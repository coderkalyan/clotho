// 23.6: an element of an interface port array is an instance; a variable cannot select it.
interface bus;
  logic [7:0] v = 8'h11;
endinterface

module m(bus p[2]);
  int k = 1;
  initial #1 $display("%h", p[k].v);
endmodule

module top;
  bus arr[2]();
  m u(.p(arr));
endmodule
