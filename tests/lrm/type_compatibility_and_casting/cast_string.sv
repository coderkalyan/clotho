// string is a casting type: a vector becomes a string of its bytes.
module top;
  logic [15:0] r = 16'h4869;
  string s;
  initial begin
    s = string'(r);
    $display("%s %0d", s, s.len());
  end
endmodule
