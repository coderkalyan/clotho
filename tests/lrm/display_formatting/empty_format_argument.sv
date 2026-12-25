// An empty argument cannot supply the value for a format specification.
module top;
  logic [7:0] v = 8'h15;
  initial begin
    $display("%d",, v);
  end
endmodule
