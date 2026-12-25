module top;
  shortreal s [2];
  initial begin
    s[1] = -2.25;
    $display("%.2f %.2f", s[0], s[1]);
  end
endmodule
