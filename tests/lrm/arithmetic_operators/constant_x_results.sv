// 11.2.1, 11.4.3: a constant division by zero, and zero to a negative power,
// have the value x; they are not errors.
module test;
  localparam logic [7:0] Q = 8'd9 / 8'd0;
  localparam logic [7:0] M = 8'd9 % 8'd0;
  localparam logic [7:0] P = 8'sd0 ** -8'sd1;
  initial begin
    $display("Q %b", Q);
    $display("M %b", M);
    $display("P %b", P);
  end
endmodule
