// The width of an integer format is an integer constant; it has no precision.
module top;
  logic [7:0] v = 8'h15;
  initial begin
    $display("%5.2d", v);
  end
endmodule
