// 11.5.1, 7.2.1: a select of a member is limited to that member. Bits past its
// ends are out of range, not bits of the neighbours.
module t;
  struct packed {
    logic [3:0] a;
    logic [7:0] b;
    logic [3:0] c;
  } s;
  int i;

  initial begin
    s = 16'h0000;
    i = 8;
    s.b[i] = 1'b1;
    $display("write above %h", s);
    s = 16'h0000;
    i = -1;
    s.b[i] = 1'b1;
    $display("write below %h", s);
    s = 16'h0000;
    i = 6;
    s.b[i +: 4] = 4'hF;
    $display("write across %h", s);
    s = 16'hF00F;
    i = 8;
    $display("read above %b", s.b[i]);
    i = -1;
    $display("read below %b", s.b[i]);
  end
endmodule
