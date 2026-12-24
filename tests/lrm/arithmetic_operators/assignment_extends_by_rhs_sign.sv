// 11.8.1, 11.8.3: an assignment sign-extends if and only if the right-hand
// side is signed; the sign of the left-hand side does not matter.
module test;
  logic        [7:0]  u = 8'hff;
  logic signed [7:0]  s = 8'shff;
  logic        [15:0] ur;
  logic signed [15:0] sr;
  initial begin
    sr = u;
    ur = s;
    $display("signed = unsigned: %h", sr);
    $display("unsigned = signed: %h", ur);
  end
endmodule
