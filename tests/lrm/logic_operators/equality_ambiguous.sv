// 11.4.5: == and != give x only when x or z bits leave the relation ambiguous;
// two known bits that differ settle it.
module t;
  logic [3:0] a, b;
  initial begin
    a = 4'b1x00; b = 4'b0000;
    $display("1x00 0000: == %b != %b", a == b, a != b);
    a = 4'b0x00; b = 4'b0000;
    $display("0x00 0000: == %b != %b", a == b, a != b);
    a = 4'b1000; b = 4'b10z0;
    $display("1000 10z0: == %b != %b", a == b, a != b);
  end
endmodule
