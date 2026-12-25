// A real format converts an integral value to real, by its value and sign and
// not by its bits.
module top;
  logic [7:0] u = 8'hff;
  int n = -3;
  initial begin
    $display("literal %f", 3);
    $display("unsigned %.1f", u);
    $display("signed %.1f", n);
  end
endmodule
