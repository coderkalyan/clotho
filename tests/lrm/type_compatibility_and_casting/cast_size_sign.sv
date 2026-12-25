// A size cast keeps the signedness of its operand, both to extend it and in its result.
module top;
  logic signed [7:0] s = -3;
  logic signed [7:0] t = 12;
  logic [7:0] u = 253;
  logic [7:0] v = 12;
  int r;
  initial begin
    r = 16'(s);
    $display("signed %0d", r);
    r = 16'(u);
    $display("unsigned %0d", r);
    r = 4'(t);
    $display("signed truncated %0d", r);
    r = 4'(v);
    $display("unsigned truncated %0d", r);
    r = 16'(s + u);
    $display("mixed %0d", r);
  end
endmodule
