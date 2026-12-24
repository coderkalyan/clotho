// 4.4.2.3, 4.9.1, 4.9.6: a #0 resumes after all Active events, including those that
// the first ones cause through assigns, ports, gates and processes.
module buffer (
  input wire i,
  output wire o
);
  assign o = i;
endmodule

module top;
  logic x = 1'b0;
  logic z = 1'b0;
  wire w, y, g;

  assign w = x;
  buffer u (.i(w), .o(y));
  and g1 (g, y, x);
  always @(y) z = y;

  initial begin
    #1 x = 1'b1;
    #0 $display("w=%b y=%b g=%b z=%b", w, y, g, z);
  end
endmodule
