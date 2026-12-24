// 11.4.13, 6.20.7: $ is the lowest or highest value of the left operand's type.
module top;
  byte s;
  byte unsigned u;
  initial begin
    s = -128;
    $display("signed %0d low %b high %b", s, s inside {[$:0]}, s inside {[0:$]});
    s = 127;
    $display("signed %0d low %b high %b", s, s inside {[$:0]}, s inside {[0:$]});
    u = 0;
    $display("unsigned %0d low %b high %b", u, u inside {[$:100]}, u inside {[100:$]});
    u = 255;
    $display("unsigned %0d low %b high %b", u, u inside {[$:100]}, u inside {[100:$]});
  end
endmodule
