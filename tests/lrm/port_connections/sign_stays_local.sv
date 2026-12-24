// 23.3.3.8: the sign attribute does not cross the hierarchy. Each side extends
// its own object by its own declaration, although the nets join at the port.
module child(input [7:0] p, input signed [7:0] q,
             output signed [7:0] r, output [7:0] t);
  wire [15:0] p_wide = p;
  wire [15:0] q_wide = q;
  assign r = 8'hFF;
  assign t = 8'hFF;
endmodule

module top;
  wire signed [7:0] s = 8'hFF;
  wire [7:0] u = 8'hFF;
  wire [7:0] from_signed;
  wire signed [7:0] from_unsigned;
  wire [15:0] fs_wide = from_signed;
  wire [15:0] fu_wide = from_unsigned;
  child c(s, u, from_signed, from_unsigned);

  initial begin
    #1 $display("unsigned input %h", c.p_wide);
    $display("signed input %h", c.q_wide);
    $display("unsigned outside %h", fs_wide);
    $display("signed outside %h", fu_wide);
  end
endmodule
