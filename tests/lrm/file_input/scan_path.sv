// Table 21-7: %m stores the hierarchical path of the calling instance. It reads
// no input, so it is not counted among the input items.
module probe #(parameter integer AT = 1);
  integer code, n;
  string s;
  initial begin
    #AT;
    code = $sscanf("7", "%m%d", s, n);
    $display("%s %0d, count %0d", s, n, code);
  end
endmodule

module top;
  probe #(1) u1 ();
  probe #(2) u2 ();
endmodule
