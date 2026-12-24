// 11.4.13 with 11.4.6: each member is its own comparison, extended by the signs of its two operands.
module top;
  logic signed [3:0] s = -1;
  logic signed [7:0] wide_signed = -1;
  logic [7:0] wide_unsigned = 8'hff;
  logic [15:0] neighbour = 16'h1234;
  initial begin
    $display("signed member %b", s inside {wide_signed});
    $display("unsigned member %b", s inside {wide_unsigned});
    $display("signed member beside a wider unsigned one %b", s inside {neighbour, wide_signed});
  end
endmodule
