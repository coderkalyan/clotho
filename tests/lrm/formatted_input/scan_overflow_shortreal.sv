// 21.3.4.3: a value that fits a real but not the shortreal destination is
// transferred as +Inf or -Inf.
module scan_overflow_shortreal;
  shortreal a, b;
  integer code;
  initial begin
    code = $sscanf("1e39 -1e39", "%f %f", a, b);
    $display("%0d %h %h", code, $shortrealtobits(a), $shortrealtobits(b));
  end
endmodule
