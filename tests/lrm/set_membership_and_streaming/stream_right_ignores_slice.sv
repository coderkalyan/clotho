// 11.4.14.2: >> ignores the slice_size and re-orders nothing.
module top;
  logic [5:0] a = 6'b11_0101;
  logic [5:0] r;
  initial begin
    r = {>>4{a}};
    $display("%b", r);
  end
endmodule
