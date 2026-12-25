// 20.9, 6.24.3: string is a bit-stream type, taken as its bytes.
module top;
  string s;
  initial begin
    s = "ab";
    $display("ones %0d", $countones(s));
    $display("zeros %0d", $countbits(s, '0));
  end
endmodule
