// Table 21-7: a number read by %d may have a sign; one read by %b, %o or %h
// may not.
module top;
  integer code, a, b;
  initial begin
    code = $sscanf("-12 +7", "%d %d", a, b); $display("d %0d %0d %0d", code, a, b);
    code = $sscanf("+1", "%b", a); $display("b %0d", code);
    code = $sscanf("-7", "%o", a); $display("o %0d", code);
    code = $sscanf("-f", "%h", a); $display("h %0d", code);
  end
endmodule
