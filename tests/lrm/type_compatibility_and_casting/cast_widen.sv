// A cast to a wider type extends by the sign of the operand, also beyond 64 bits.
module top;
  typedef logic [99:0] wide_t;
  localparam int K = int'(-8'sd3);
  logic signed [7:0] s = 8'shFD;
  logic [7:0] u = 8'hFD;
  initial begin
    $display("constant %0d", K);
    $display("int %0d", int'(s));
    $display("signed %h", wide_t'(s));
    $display("unsigned %h", wide_t'(u));
    $display("size %h", 100'(s));
    $display("unknown %b", 8'(4'sbx011));
  end
endmodule
