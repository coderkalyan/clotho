// 7.2.1: a packed structure is used as a whole with arithmetic and logical
// operators, so a carry passes from one member to the next.
module t;
  struct packed {
    logic [7:0] hi;
    logic [7:0] lo;
  } s;

  initial begin
    s = 16'h00FF;
    s = s + 16'h0001;
    $display("%h %h", s.hi, s.lo);
    s++;
    $display("%h %h", s.hi, s.lo);
    s += 16'h00FF;
    $display("%h %h", s.hi, s.lo);
    $display("%h %b %b", ~s, |s, !s);
  end
endmodule
