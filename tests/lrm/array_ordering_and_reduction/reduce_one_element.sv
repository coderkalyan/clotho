// 7.12.3, 18.5.7.2: one element is joined to nothing, so it is returned as it is, x and z too.
module top;
  logic [3:0] a[1] = '{4'b1z0x};
  initial begin
    $display("sum %b", a.sum());
    $display("product %b", a.product());
    $display("and %b", a.and());
    $display("or %b", a.or());
    $display("xor %b", a.xor());
  end
endmodule
