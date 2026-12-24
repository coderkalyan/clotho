// 11.4.13, 6.20.7: $ also bounds ranges of real and string values.
module top;
  real r;
  string s;
  initial begin
    r = -1.0e300;
    $display("low real %b %b", r inside {[$:0.0]}, r inside {[0.0:$]});
    r = 1.0e300;
    $display("high real %b %b", r inside {[$:0.0]}, r inside {[0.0:$]});
    s = "apple";
    $display("low string %b %b", s inside {[$:"m"]}, s inside {["m":$]});
    s = "zebra";
    $display("high string %b %b", s inside {[$:"m"]}, s inside {["m":$]});
  end
endmodule
