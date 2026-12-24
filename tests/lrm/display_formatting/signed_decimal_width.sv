// The automatic width of a signed %d has room for the most negative value, sign
// included, whatever the value is.
module top;
  logic signed [3:0] n = 4'sd5;
  logic signed [7:0] b = 8'sd5;
  int i = 5;
  initial begin
    $display("4 bits [%d]", n);
    $display("positive [%d]", b);
    b = -8'sd5;
    $display("negative [%d]", b);
    b = 8'sh80;
    $display("minimum [%d]", b);
    b = 'x;
    $display("unknown [%d]", b);
    $display("int [%d]", i);
    $display("default [", i, "]");
  end
endmodule
