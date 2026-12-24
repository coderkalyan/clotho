// 21.3.4.3: only matched items are assigned. The second part-select overlaps the first, but
// its conversion fails, so it writes nothing back over the first.
module top;
  integer code;
  logic [15:0] v;
  initial begin
    v = 16'ha5a5;
    code = $sscanf("1 q", "%h %h", v[7:0], v[11:4]);
    $display("%0d %h", code, v);
  end
endmodule
