// The conditional operator selects between arrays of equivalent types.
module top;
  int d [];
  bit signed [31:0] e [];
  int r [];
  bit c;
  initial begin
    d = '{1, 2};
    e = '{3, 4, 5};
    c = 0;
    r = c ? d : e;
    $display("false %0d %0d", r.size(), r[0]);
    c = 1;
    r = c ? d : e;
    $display("true %0d %0d", r.size(), r[0]);
  end
endmodule
