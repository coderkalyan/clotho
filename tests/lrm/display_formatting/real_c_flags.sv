// Real formats have the full formatting capabilities of C, so the flags for
// left-justification, sign and zero fill apply.
module top;
  real r = 3.14159265;
  initial begin
    $display(":%-8.2f:", r);
    $display(":%+.1f:", r);
    $display(":%08.3f:", r);
  end
endmodule
