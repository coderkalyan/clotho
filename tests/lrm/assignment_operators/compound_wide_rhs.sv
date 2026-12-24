// 11.4.1, 11.6.1: b /= w is b = b / w, computed at the wider width: 10 / 258.
module top;
  logic [7:0] b;
  logic [15:0] w;
  initial begin
    b = 8'd10;
    w = 16'h0102;
    b /= w;
    $display("b=%0d", b);
  end
endmodule
