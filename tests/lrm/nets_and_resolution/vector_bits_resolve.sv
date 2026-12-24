// 6.7.1: a net is composed of bits, each resolved from the drivers of that bit.
module top;
  wire [3:0] v, r, p, q;
  assign v = 4'b01zz;
  assign v = 4'bzz10;
  assign r = 4'b1010;
  assign r[1:0] = 2'b00;
  assign p[3:1] = 3'b101;
  assign p[2:0] = 3'b001;
  assign q[2:1] = 2'b10;
  initial begin
    #1;
    $display("whole and whole %b", v);
    $display("whole and select %b", r);
    $display("two selects %b", p);
    $display("one select %b", q);
  end
endmodule
