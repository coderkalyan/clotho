// A real format takes a minimum field width and a number of fractional digits.
module top;
  real r = 3.14159265;
  initial begin
    $display(":%10.3f:", r);
    $display(":%.2f:", r);
    $display(":%0.1f:", r);
    $display(":%12.2e:", r);
    $display(":%4.0f:", 2.0);
  end
endmodule
