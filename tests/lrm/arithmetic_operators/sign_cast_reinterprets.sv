// 11.7, 6.24.1, 11.8.2: $signed, $unsigned and the sign casts keep size and
// bits and change only the sign. The result is an operand like any other: it is
// extended by the sign of the whole expression.
module test;
  logic        [7:0] u = 8'hff, u0 = 8'd0;
  logic signed [7:0] s = 8'shff;
  logic              bit1 = 1'b1;
  logic [15:0] r;
  initial begin
    r = $signed(u);
    $display("$signed(u) = %h", r);
    r = signed'(u);
    $display("signed'(u) = %h", r);
    r = $unsigned(s);
    $display("$unsigned(s) = %h", r);
    r = unsigned'(s);
    $display("unsigned'(s) = %h", r);
    r = $signed(bit1);
    $display("$signed of one bit = %h", r);
    r = $signed(u) + u0;
    $display("$signed(u) + unsigned = %h", r);
    r = signed'(u) + u0;
    $display("signed'(u) + unsigned = %h", r);
  end
endmodule
