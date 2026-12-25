// %q is not a format specification.
module top;
  logic [7:0] v = 8'h15;
  initial begin
    $display("%q", v);
  end
endmodule
