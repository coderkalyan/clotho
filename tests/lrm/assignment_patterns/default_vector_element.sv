// 10.9.1: default assigns the value to a simple bit vector element as a whole, not to each bit.
module top;
  logic [7:0] a [2];
  initial begin
    a = '{default:1};
    $display("%h %h", a[0], a[1]);
  end
endmodule
