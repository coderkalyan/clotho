// The default radix of the task does not reach an argument that has %p: its
// integers print in decimal. The value fills the three columns of its width.
module top;
  logic [7:0] v = 8'd200;
  initial begin
    $displayh("h %p", v);
    $displayo("o %p", v);
    $displayb("b %p", v);
  end
endmodule
