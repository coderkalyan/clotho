// An expression left over after the format specifications are used up, or
// placed before any literal, is displayed in the default format of the task.
module top;
  logic [3:0] a = 4'd3;
  logic [7:0] b = 8'd7;
  initial begin
    $display("%0d:", a, b, ":");
    $display(b, ":%0d", a);
    $displayh("%0d:", a, b);
  end
endmodule
