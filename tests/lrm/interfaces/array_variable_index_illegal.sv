// 23.6: an interface array is an array of instances; a variable cannot select from it.
interface bus;
  logic [7:0] v = 8'h11;
endinterface

module top;
  int k = 1;
  bus arr[2]();
  initial #1 $display("%h", arr[k].v);
endmodule
