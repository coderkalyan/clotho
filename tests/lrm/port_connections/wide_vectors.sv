// 23.3.3.8, 10.7, 23.3.3.3: sign extension into a port and division of a port
// over a concatenation hold beyond 64 bits.
module wide_in(input [99:0] p);
endmodule

module wide_out(output logic [99:0] o);
  initial o = {36'h987654321, 64'h0123456789abcdef};
endmodule

module top;
  logic signed [69:0] s = -2;
  wire [35:0] a;
  wire [63:0] b;
  wide_in i(s);
  wide_out o({a, b});

  initial begin
    #1 $display("extended %h", i.p);
    $display("divided %h %h", a, b);
  end
endmodule
