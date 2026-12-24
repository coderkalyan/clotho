// 28.7: MOS switches are unidirectional, so a driver on the output does not reach the data net.
module top;
  wire i1, o1, i2, o2;
  assign o1 = 1'b1;
  assign o2 = 1'b1;
  nmos s1 (o1, i1, 1'b1);
  cmos s2 (o2, i2, 1'b1, 1'b0);
  initial begin
    #1;
    $display("nmos data=%v output=%v", i1, o1);
    $display("cmos data=%v output=%v", i2, o2);
  end
endmodule
