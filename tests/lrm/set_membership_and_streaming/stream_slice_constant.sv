// 11.4.14.2: a constant slice_size is a number of bits, 1 by default; blocks reverse, bits within them do not.
module top;
  localparam int W = 8;
  logic [31:0] a = 32'h12345678;
  logic [31:0] r;
  initial begin
    r = {<<{a}};
    $display("default %h", r);
    r = {<<16{a}};
    $display("literal %h", r);
    r = {<<W{a}};
    $display("parameter %h", r);
    r = {<<(W / 2){a}};
    $display("expression %h", r);
  end
endmodule
