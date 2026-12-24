// 21.3.4.3: %h shall not be used with an unpacked array of byte; only %s may.
module top;
  byte b [0:2];
  integer code;
  initial begin
    code = $sscanf("abc", "%h", b);
    $display("%0d", code);
  end
endmodule
