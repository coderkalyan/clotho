// Bits overlay by position, as in a packed union, whatever their indices.
module top;
  wire [7:0] down;
  wire [0:7] up;
  assign down = 8'b11010010;
  alias down = up;

  initial begin
    #1 $display("up=%b up[0]=%b up[7]=%b", up, up[0], up[7]);
    $finish;
  end
endmodule
