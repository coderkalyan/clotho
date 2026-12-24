// 7.12.3, 11.4.3: an x bit in any element makes an arithmetic result x, even times zero.
module top;
  logic [3:0] a[] = '{4'b0x01, 4'b0000};
  logic [3:0] y;
  initial begin
    y = a.sum();
    $display("sum %b", y);
    y = a.product();
    $display("product %b", y);
  end
endmodule
