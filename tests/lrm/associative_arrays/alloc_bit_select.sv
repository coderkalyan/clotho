// 7.8.7: writing one bit of a nonexistent element leaves the other bits at the
// element's initial value.
module top;
  bit [7:0] a[int] = '{default: 8'hF0};
  logic [3:0] b[int];
  initial begin
    a[3][0] = 1'b1;
    $display("user default %h", a[3]);
    b[3][0] = 1'b1;
    $display("type default %b", b[3]);
  end
endmodule
