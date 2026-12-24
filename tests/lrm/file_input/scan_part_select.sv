// 21.3.4.3: a part-select as the destination receives the value; the other bits
// of the vector keep theirs.
module top;
  integer code;
  logic [31:0] v;
  initial begin
    v = 32'hffffffff;
    code = $sscanf("a5", "%h", v[15:8]);
    $display("%0d %h", code, v);
  end
endmodule
