// 6.20.1: a data type covers its whole list_of_param_assignments, and ends at the next keyword.
module m #(parameter int A = 1, B = 2, parameter C = 3, type T = int, U = int);
  task show();
    real r;
    r = B / 2;
    $display("B / 2 %f", r);
    r = C / 2;
    $display("C / 2 %f", r);
    $display("T %0d U %0d", $bits(T), $bits(U));
  endtask
endmodule
module top;
  m #(1, 2.7, 2.7, shortint, byte) u();
  initial u.show();
endmodule
