// The second %0d has no corresponding expression argument.
module top;
  logic [7:0] v = 8'h15;
  initial begin
    $display("%0d %0d", v);
  end
endmodule
