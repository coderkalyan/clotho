// 25.3: one instantiation gives its parameter value to a scalar and to every array element.
interface myinterface #(parameter int P = 7);
endinterface

module top;
  myinterface plain();
  myinterface #(100) scalar1(), vector[9:0]();
  initial $display("%0d %0d %0d %0d", plain.P, scalar1.P, vector[0].P, vector[9].P);
endmodule
