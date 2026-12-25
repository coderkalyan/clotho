// 21.3.4.3 with 5.9: text read by %s into a wider integral variable is right
// justified and filled with zeros.
module top;
  integer code;
  logic [31:0] v;
  initial begin
    v = 32'hffffffff;
    code = $sscanf("ab", "%s", v);
    $display("%0d %h", code, v);
  end
endmodule
