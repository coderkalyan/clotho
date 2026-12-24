// 21.3.4.3: an argument too small for the converted input receives its LSBs.
module top;
  integer code;
  int n;
  logic [7:0] v;
  logic [15:0] s;
  initial begin
    code = $sscanf("1234", "%h", v);       $display("h %0d %h", code, v);
    code = $sscanf("4294967298", "%d", n); $display("d %0d %0d", code, n);
    code = $sscanf("hello", "%s", s);      $display("s %0d %s", code, s);
  end
endmodule
