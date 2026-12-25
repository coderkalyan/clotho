// 12.5.4, 11.4.13: case inside compares nonintegral values with ==, so it takes
// reals. Legal counterpart of real_case and real_case_label.
module top;
  real r;
  int  n;
  initial begin
    r = 2.5;
    case (r) inside 3: n = 1; 2.5: n = 2; default: n = 3; endcase
    $display("value %0d", n);
    case (r) inside [2.75:3.5]: n = 1; [2.25:2.75]: n = 2; default: n = 3; endcase
    $display("range %0d", n);
  end
endmodule
