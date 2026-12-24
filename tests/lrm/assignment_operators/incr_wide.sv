// 11.4.2, 11.3.6: ++ and -- carry through the whole vector, however wide, and the value yielded
// does not follow later changes of the vector.
module top;
  logic [127:0] w, y;
  initial begin
    w = 128'hffff_ffff_ffff_ffff;
    y = w++;
    $display("postfix y=%h", y);
    $display("carry w=%h", w);
    y = (w += 1);
    w = 0;
    $display("compound y=%h", y);
    w = 128'h1_0000_0000_0000_0000;
    w--;
    $display("borrow w=%h", w);
  end
endmodule
