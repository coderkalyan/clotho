// %u is not defined on unpacked arrays.
module top;
  logic [31:0] a [2] = '{32'h41424241, 32'h43444443};
  initial begin
    $display("%u", a);
  end
endmodule
