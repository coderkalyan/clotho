// 10.9.1: when the target itself is a packed array, default sets each of its elements.
module top;
  logic [1:0][3:0] v;
  initial begin
    v = '{default:1};
    $display("%h", v);
  end
endmodule
