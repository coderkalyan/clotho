// An array is filled from its left bound, not from its lowest index, and converts back the same way.
module top;
  typedef byte down_t [1:0];
  typedef byte up_t [0:1];
  down_t d;
  up_t u;
  initial begin
    d = down_t'(16'h1234);
    $display("down %h %h", d[1], d[0]);
    u = up_t'(16'h1234);
    $display("up %h %h", u[0], u[1]);
    $display("back %h", shortint'(d));
  end
endmodule
