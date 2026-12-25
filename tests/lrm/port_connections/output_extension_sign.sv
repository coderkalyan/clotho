// 23.3.3.8, 10.7: for an output the port is the source, so its sign decides how
// the value is extended into the wider variable outside.
module child(output logic signed [3:0] s, output logic [3:0] u);
  initial begin
    s = 4'b1000;
    u = 4'b1000;
  end
endmodule

module top;
  logic [7:0] from_signed;
  logic signed [7:0] from_unsigned;
  child c(from_signed, from_unsigned);

  initial begin
    #1 $display("signed port %b", from_signed);
    $display("unsigned port %b", from_unsigned);
  end
endmodule
